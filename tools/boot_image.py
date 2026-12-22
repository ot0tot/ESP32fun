#!/usr/bin/env python3
"""Sign/inspect protected SRAM application containers; never open hardware."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey,Ed25519PublicKey
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey,X25519PublicKey
from cryptography.exceptions import InvalidSignature
from check_images import validate_image
from esp32fun import output_directory,find_compiler
from runtime_manifest import source_sha256
from targets import TARGETS
ROOT=Path(__file__).resolve().parents[1]
HEADER=512

def memory(chip):
    return next(r for r in json.loads((ROOT/'esp32fun/targets/boot-memory.json').read_text())['targets'] if r['chip']==chip)

def group(chip):return 0 if chip=='esp32c2' else 1

def valid_clock(hz,timeout):
    if not 20000000<=hz<=80000000 or hz%1000000 or not 1000<=timeout<=60000000:
        raise ValueError('Explicit stable source clock and bounded trial period required')

def public_key_valid(key):
    if len(key)!=32:raise ValueError('A public key is exactly 32 raw bytes')
    # Public Edwards-to-Montgomery map from RFC 7748, section 4.1. A fixed
    # public scalar and OpenSSL's null-secret rejection detect small-order keys.
    # This does not implement signing, exchange, or a private-key operation.
    y=int.from_bytes(key,'little')&((1<<255)-1);p=(1<<255)-19
    if y>=p or y==1:raise ValueError('Noncanonical or small-order public key')
    u=((1+y)*pow(1-y,-1,p)%p).to_bytes(32,'little')
    try:X25519PrivateKey.from_private_bytes(bytes([0x42])*32).exchange(X25519PublicKey.from_public_bytes(u))
    except ValueError as e:raise ValueError('Small-order public key') from e

def describe(blob,chip,key,hz,timeout,minimum=1,maximum=(1<<64)-1,slot_bytes=0x180000):
    valid_clock(hz,timeout);public_key_valid(key);m=memory(chip)
    if not HEADER<len(blob)<=min(slot_bytes,0x1000000):raise ValueError('Image length outside slot')
    h=blob[:HEADER];body=blob[HEADER:]
    fmt,hsize,cid,count,total,entry,version,payload,flags=struct.unpack_from('<IIIIIIQII',h,8)
    if h[:8]!=b'ESP32AB1' or (fmt,hsize,cid,total,payload,flags)!=(1,HEADER,m['chip_id'],len(blob),len(body),0) or not 1<=count<=16:
        raise ValueError('Invalid container header')
    if h[48:64]!=bytes.fromhex(m['memory_id']) or any(h[144:160]+h[432:448]):raise ValueError('Wrong memory profile or reserved bytes')
    if struct.unpack_from('<IIII',h,416)!=(group(chip),hz,timeout,1):raise ValueError('Wrong inherited watchdog policy')
    if not minimum<=version<=maximum or not version:raise ValueError('Version outside permitted range')
    if h[64:80]!=hashlib.sha512(key).digest()[:16]:raise ValueError('Untrusted key ID')
    spans=[];segments=[];cursor=0;entry_count=0;a=m['application']
    for i in range(16):
        d=h[160+16*i:176+16*i]
        if i>=count:
            if any(d):raise ValueError('Nonzero unused segment')
            continue
        address,length,offset,permission=struct.unpack('<IIII',d)
        if not length or (address|length|offset)&3 or offset!=cursor or length>len(body)-cursor or permission not in (1,2):
            raise ValueError('Invalid segment geometry')
        start,size=(a['iram'],a['iram_length']) if permission==1 else (a['dram'],a['dram_length'])
        if not start<=address<address+length<=start+size:raise ValueError('Segment outside application SRAM')
        physical=address-(m['alias'] if permission==1 else 0)
        if any(physical<end and begin<physical+length for begin,end in spans):raise ValueError('Physical segment overlap')
        if any(physical<e['physical']+e['bytes'] and e['physical']<physical+length for e in m['loader_exclusions']):
            raise ValueError('Segment overlaps loader')
        spans.append((physical,physical+length));cursor+=length
        entry_count+=int(permission==1 and address<=entry<address+length)
        segments.append(dict(address=address,length=length,offset=offset,flags=permission))
    if cursor!=len(body) or entry&3 or entry_count!=1:raise ValueError('Invalid payload coverage/entry')
    try:Ed25519PublicKey.from_public_bytes(key).verify(h[448:],h[:448])
    except InvalidSignature as e:raise ValueError('Invalid Ed25519 signature') from e
    if hashlib.sha512(body).digest()!=h[80:144]:raise ValueError('Payload digest mismatch')
    return dict(chip=chip,bytes=len(blob),entry=entry,version=version,segments=segments,
                memory_id=m['memory_id'],key_id=h[64:80].hex(),trial_group=group(chip),input_hz=hz,timeout_us=timeout)

def rom_segments(blob):
    offset=24;segments=[]
    for _ in range(blob[1]):
        address,size=struct.unpack_from('<II',blob,offset);offset+=8
        segments.append((address,blob[offset:offset+size]));offset+=size
    return segments

def pack_segments(chip,segments,entry,seed,version,hz,timeout,slot_bytes=0x180000):
    if len(seed)!=32:raise ValueError('Seed must be exactly 32 bytes')
    valid_clock(hz,timeout);m=memory(chip);a=m['application']
    if not 0<version<1<<64:raise ValueError('Version must be a nonzero uint64')
    if not 1<=len(segments)<=16:raise ValueError('Segment count outside container limit')
    if not 0<=entry<1<<32 or any(not 0<=address<1<<32 or not data or len(data)%4 for address,data in segments):
        raise ValueError('Segment/entry cannot be encoded')
    if HEADER+sum(len(data) for _,data in segments)>min(slot_bytes,0x1000000):raise ValueError('Payload exceeds slot')
    signer=Ed25519PrivateKey.from_private_bytes(seed);key=signer.public_key().public_bytes_raw()
    body=b''.join(data for _,data in segments);h=bytearray(HEADER)
    h[:8]=b'ESP32AB1';struct.pack_into('<IIIIIIQII',h,8,1,HEADER,m['chip_id'],len(segments),HEADER+len(body),entry,version,len(body),0)
    h[48:64]=bytes.fromhex(m['memory_id']);h[64:80]=hashlib.sha512(key).digest()[:16];h[80:144]=hashlib.sha512(body).digest()
    cursor=0
    for i,(address,data) in enumerate(segments):
        permission=1 if a['iram']<=address<a['iram']+a['iram_length'] else 2
        struct.pack_into('<IIII',h,160+16*i,address,len(data),cursor,permission);cursor+=len(data)
    struct.pack_into('<IIII',h,416,group(chip),hz,timeout,1);h[448:]=signer.sign(h[:448])
    blob=bytes(h)+body;describe(blob,chip,key,hz,timeout,slot_bytes=slot_bytes)
    return blob,key

def checked_project(project,chip):
    project=Path(project).resolve();out=output_directory(project,chip);m=json.loads((out/'manifest.json').read_text())
    if m['chip']!=chip or m['boot']!='rom-flash' or m['radio_archives_linked']:
        raise ValueError('Wrong target/boot mode or forbidden radio archives')
    if m['source_hash_format']!='sha256-lf':raise ValueError('Wrong source hash format')
    for name,digest in m['source_sha256'].items():
        path=(project/name[len('project/'):] if name.startswith('project/') else ROOT/name).resolve()
        root=project if name.startswith('project/') else ROOT
        if not path.is_relative_to(root) or source_sha256(path)!=digest:raise ValueError('Changed build input')
    for name,digest in m['artifacts_sha256'].items():
        path=(out/name).resolve()
        if not path.is_relative_to(out) or hashlib.sha256(path.read_bytes()).hexdigest()!=digest:raise ValueError('Changed build artifact')
    return out,m

def selector_binding(project,chip):
    out,m=checked_project(project,chip)
    return _selector_symbols(out,m,chip)

def _selector_symbols(out,m,chip):
    """Inspect symbols after the caller checked this manifest and all artifacts."""
    if m.get('memory_profile') not in ('direct','boot-selector') or 'boot_selector' not in m['features']:
        raise ValueError('Build a protected selector before binding its mailbox')
    validate_image(out/'firmware.bin',chip,m['memory_profile'])
    cc=find_compiler(chip=chip);nm=cc.with_name(cc.name.replace('gcc','nm'));symbols={}
    for row in subprocess.check_output([str(nm),'-S','--defined-only',str(out/'firmware.elf')],text=True).splitlines():
        fields=row.split()
        if len(fields)==4:symbols[fields[3]]=(int(fields[0],16),int(fields[1],16),fields[2])
        elif len(fields)==3:symbols[fields[2]]=(int(fields[0],16),0,fields[1])
    address,size,kind=symbols.get('fun_boot_mailbox',(0,0,''))
    from targets import memory_target
    target=memory_target(chip,memory_profile=m['memory_profile'])
    first=symbols.get('__bss_start',(0,))[0];last=symbols.get('__bss_end',(0,))[0]
    if size!=160 or kind not in ('b','B') or address&3 or not target['dram']<=first<=address<address+size<=last<=target['dram']+target['dram_length']:
        raise ValueError('Mailbox is not entirely in protected loader BSS')
    epoch,epoch_size,kind=symbols.get('fun_boot_epoch',(0,0,''))
    first=symbols.get('__noinit_start',(0,))[0];last=symbols.get('__noinit_end',(0,))[0]
    if epoch_size!=8 or kind not in ('b','B') or epoch&3 or not target['dram']<=first<=epoch<epoch+8<=last<=target['dram']+target['dram_length']:
        raise ValueError('Diagnostic epoch is not entirely in protected retained loader SRAM')
    return dict(chip=chip,selector_build_id=m['build_id'],selector_image_sha256=m['artifacts_sha256']['firmware.bin'],
        mailbox_address=address,mailbox_bytes=size,epoch_address=epoch,epoch_bytes=8,
        defines=[f'FUN_BOOT_HANDOFF_ADDRESS={address:#x}',f'FUN_BOOT_EPOCH_ADDRESS={epoch:#x}'])

def prepare_project(project,chip,seed,version,hz,timeout,slot_bytes,selector=None):
    out,m=checked_project(project,chip)
    if m.get('memory_profile')!='boot-app' or 'watchdog_boot' not in m['features']:
        raise ValueError('Build a boot-app with watchdog_boot before signing')
    if selector is not None:
        binding=selector_binding(selector,chip)
        for expected in binding['defines']:
            macro,_,value=expected.partition('=')
            definitions=[x.partition('=')[2] for x in m['defines'] if x.partition('=')[0]==macro]
            if len(definitions)!=1 or int(definitions[0],0)!=int(value,0):raise ValueError('Application does not bind the current selector '+macro)
    validate_image(out/'firmware.bin',chip,'boot-app');blob=(out/'firmware.bin').read_bytes();segments=rom_segments(blob)
    cc=find_compiler(chip=chip);nm=cc.with_name(cc.name.replace('gcc','nm'))
    matches=[]
    for row in subprocess.check_output([str(nm),'-S','--defined-only',str(out/'firmware.elf')],text=True).splitlines():
        fields=row.split()
        if len(fields)==4 and fields[3]=='fun_watchdog_boot_policy':matches.append((int(fields[0],16),int(fields[1],16)))
    if len(matches)!=1 or matches[0][1]!=20:raise ValueError('Missing/ambiguous compiled watchdog policy')
    address,_=matches[0];policies=[data[address-start:address-start+20] for start,data in segments if start<=address and address+20<=start+len(data)]
    if len(policies)!=1:raise ValueError('Compiled policy is not initialized image data')
    g,clock,period,budget,strict=struct.unpack('<IIIII',policies[0])
    if (g,clock,period,strict)!=(group(chip),hz,timeout,1) or not 64<=budget<=65536:
        raise ValueError('Compiled policy does not match strict selector inheritance')
    return pack_segments(chip,[(a,d) for a,d in segments if d],m['image']['entry'],seed,version,hz,timeout,slot_bytes)

def create_file(path,data,mode=0o644):
    path=Path(path)
    with os.fdopen(os.open(path,os.O_CREAT|os.O_EXCL|os.O_WRONLY,mode),'wb') as output:output.write(data)

def main():
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest='command',required=True)
    k=sub.add_parser('keygen');k.add_argument('--output',type=Path,required=True)
    b=sub.add_parser('selector');b.add_argument('--project',type=Path,required=True);b.add_argument('--chip',choices=list(TARGETS),required=True)
    s=sub.add_parser('pack');s.add_argument('--project',type=Path,required=True);s.add_argument('--seed-file',type=Path,required=True)
    s.add_argument('--output',type=Path,required=True);s.add_argument('--version',type=int,required=True)
    s.add_argument('--selector-project',type=Path,help='Check compiled application mailbox/epoch addresses against this selector')
    i=sub.add_parser('inspect');i.add_argument('--image',type=Path,required=True);i.add_argument('--public-key',type=Path,required=True)
    for parser in (s,i):
        parser.add_argument('--chip',choices=list(TARGETS),required=True);parser.add_argument('--source-hz',type=int,required=True)
        parser.add_argument('--timeout-us',type=int,default=2000000);parser.add_argument('--slot-bytes',type=lambda v:int(v,0),default=0x180000)
    a=p.parse_args()
    if a.command=='selector':print(json.dumps(dict(selector_binding(a.project,a.chip),hardware_accessed=False)));return
    if a.command=='keygen':
        if a.output.suffix!='.boot-key':raise ValueError('Private seed filename must end in .boot-key')
        key=Ed25519PrivateKey.generate();create_file(a.output,key.private_bytes_raw(),0o600)
        public=key.public_key().public_bytes_raw();print(json.dumps(dict(public_key=public.hex(),key_id=hashlib.sha512(public).digest()[:16].hex())));return
    if a.command=='pack':
        blob,public=prepare_project(a.project,a.chip,a.seed_file.read_bytes(),a.version,a.source_hz,a.timeout_us,a.slot_bytes,a.selector_project)
        create_file(a.output,blob);report=describe(blob,a.chip,public,a.source_hz,a.timeout_us,slot_bytes=a.slot_bytes)
    else:report=describe(a.image.read_bytes(),a.chip,a.public_key.read_bytes(),a.source_hz,a.timeout_us,slot_bytes=a.slot_bytes)
    print(json.dumps(dict(report,hardware_accessed=False)))
if __name__=='__main__':
    try:main()
    except (ValueError,OSError,subprocess.SubprocessError) as error:raise SystemExit('boot_image: '+str(error))

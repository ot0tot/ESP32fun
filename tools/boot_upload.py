#!/usr/bin/env python3
"""Bounded serial delivery to the signed-image boot selector."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import time
import zlib

class UpdateRejected(ValueError):
    def __init__(self,reply):self.reply=reply;super().__init__('Selector rejected operation: '+str(reply))

def fields(line,op):
    prefix='UPD '+op+' '
    if not line.startswith(prefix):raise ValueError('Wrong selector response')
    values={}
    for item in line[len(prefix):].split():
        key,separator,value=item.partition('=')
        if not separator or key in values:raise ValueError('Malformed selector response')
        if key=='build':
            if not re.fullmatch(r'runtime-[0-9a-f]{20}',value):raise ValueError('Malformed build token')
            values[key]=value
        else:
            if not re.fullmatch(r'-?[0-9]+',value):raise ValueError('Malformed selector response')
            values[key]=int(value)
    expected={'build','epoch','rc','ready','active','received','total','phase','confirmed','candidate','seq_lo','seq_hi','open','query'}
    if set(values)!=expected or any(not 0<=values[k]<=0xffffffff for k in expected-{'build','rc','query'}) or not values['epoch']:
        raise ValueError('Incomplete selector status')
    for k in ('ready','active','open'):
        if values[k] not in (0,1):raise ValueError('Invalid selector flag')
    if values['phase'] not in range(5) or any(values[k] not in (0,1,0xffffffff) for k in ('confirmed','candidate')) or values['received']>values['total']:
        raise ValueError('Invalid selector state/range')
    values['sequence']=values['seq_lo']|(values['seq_hi']<<32)
    return values

class SerialUpdater:
    """Serialized request/reply. No implicit reset, reflash, retry or resume.

    Caller supplies the stream; importing this module never opens a device.
    A lost write reply is recovered by an explicit exact duplicate command.
    A reset requires a clean begin, not inference from partially written flash.
    """
    def __init__(self,stream,event=None,expected_build=None):
        self.stream=stream;self.event=event or (lambda value:None);self.pending=bytearray();self.build=expected_build
    def send(self,command):
        if any(ord(c)<32 or ord(c)>126 for c in command):raise ValueError('One printable ASCII command required')
        data=(command+'\n').encode('ascii')
        if len(data)>600:raise ValueError('Oversized request')
        self.event(dict(tx=command));count=self.stream.write(data)
        if count!=len(data):raise OSError('Partial serial write')
        self.stream.flush()
    def line(self,deadline):
        while time.monotonic()<deadline:
            if b'\n' in self.pending:
                data,_,tail=self.pending.partition(b'\n');self.pending[:]=tail
                reply=data.rstrip(b'\r').decode('ascii',errors='strict');self.event(dict(rx=reply));return reply
            available=getattr(self.stream,'in_waiting',0)
            self.pending.extend(self.stream.read(min(1024,available) if available else 1))
            if len(self.pending)>4096:raise ValueError('Unbounded selector response')
        raise TimeoutError('Selector response timeout')
    def request(self,command,timeout=15,check=True):
        op=command.split(' ',1)[0]
        if op not in set('BMOXQAFIW') or len(op)!=1:raise ValueError('Not a request/reply operation')
        self.send(command);deadline=time.monotonic()+timeout
        while True:
            line=self.line(deadline)
            if line.startswith('UPD '+op+' '):
                reply=fields(line,op)
                if self.build is not None and reply['build']!=self.build:raise ValueError('Unexpected selector build')
                self.build=reply['build']
                if check and reply['rc'] != 0 and not (reply['rc'] == -70 and op in ('O', 'Q')):raise UpdateRejected(reply)
                return reply
            if line.startswith('APP HEALTH '):raise ValueError('Application is running; explicitly return to its selector first')
    def write(self,offset,data,check=True):
        if not 0<=offset<=0xffffffff or not 1<=len(data)<=256:raise ValueError('Chunk range')
        return self.request(f'W {offset} {zlib.crc32(data)} {data.hex()}',check=check)
    def prepare(self):
        status=self.request('M',check=False)
        if not status['open']:status=self.request('O')
        if not status['ready']:status=self.request('Q')
        if status['query'] or not status['ready']:raise ValueError('Selector engine is not ready')
        return status
    def upload(self,blob,slot,factory=False,chunk=128,duplicate_every=0,chunk_pattern=None):
        if slot not in (0,1) or not 1<=chunk<=256 or len(blob)<=512 or len(blob)&3:raise ValueError('Image/slot/chunk range')
        if chunk_pattern is not None and (not 1<=len(chunk_pattern)<=16 or any(not 1<=n<=256 for n in chunk_pattern)):
            raise ValueError('Chunk pattern range')
        started=time.perf_counter_ns()
        initial=self.request(f'I {slot} {len(blob)} {int(factory)}')
        if not initial['active'] or initial['received'] or initial['total']!=len(blob):raise ValueError('Begin did not start exact image')
        chunks=duplicates=0
        at=0;sizes={}
        while at<len(blob):
            n=chunk_pattern[chunks%len(chunk_pattern)] if chunk_pattern else chunk
            data=blob[at:at+n];reply=self.write(at,data)
            if not reply['active'] or reply['received']!=at+len(data) or reply['total']!=len(blob) or \
               reply['sequence']!=initial['sequence'] or reply['epoch']!=initial['epoch']:
                raise ValueError('Incorrect chunk acknowledgment')
            chunks+=1
            sizes[len(data)]=sizes.get(len(data),0)+1
            if duplicate_every and chunks%duplicate_every==0:
                duplicate=self.write(at,data)
                if duplicate['received']!=reply['received']:raise ValueError('Duplicate advanced the transfer')
                duplicates+=1
            at+=len(data)
        final=self.request('F',timeout=60)
        if final['active'] or final['phase']!=2 or final['candidate']!=slot or not final['ready'] or final['received']!=len(blob) or \
           final['sequence']!=initial['sequence']+1 or final['confirmed']!=initial['confirmed'] or final['epoch']!=initial['epoch']:
            raise ValueError('Finish did not stage exact candidate')
        elapsed=(time.perf_counter_ns()-started)/1e9
        return dict(bytes=len(blob),chunks=chunks,chunk_sizes=sizes,duplicates=duplicates,elapsed_seconds=elapsed,
            delivered_bytes_per_second=len(blob)/elapsed if elapsed>0 else None,image_sha256=hashlib.sha256(blob).hexdigest(),status=final)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--image',type=Path,required=True);p.add_argument('--public-key',type=Path,required=True)
    p.add_argument('--chip',required=True);p.add_argument('--source-hz',type=int,required=True);p.add_argument('--timeout-us',type=int,default=2000000)
    p.add_argument('--slot-bytes',type=lambda v:int(v,0),default=0x180000)
    p.add_argument('--slot',type=int,choices=(0,1),required=True);p.add_argument('--factory',action='store_true');p.add_argument('--chunk',type=int,default=128)
    p.add_argument('--port');p.add_argument('--run',action='store_true');p.add_argument('--boot',action='store_true');a=p.parse_args()
    # Independently verify authority/geometry BEFORE importing serial or opening
    # any port. Inspection is the default; the caller explicitly requests writes.
    from boot_image import describe
    blob=a.image.read_bytes();info=describe(blob,a.chip,a.public_key.read_bytes(),a.source_hz,a.timeout_us,slot_bytes=a.slot_bytes)
    if not 1<=a.chunk<=256:raise ValueError('Chunk size must be 1..256')
    if not a.run:print(json.dumps(dict(image=info,hardware_accessed=False)));return
    if not a.port:p.error('--port required with --run')
    import serial
    stream=serial.Serial(port=None,baudrate=115200,timeout=.05,write_timeout=3)
    stream.dtr=stream.rts=False;stream.port=a.port
    try:
        stream.open();client=SerialUpdater(stream);client.prepare()
        report=client.upload(blob,a.slot,a.factory,a.chunk)
        if a.boot:client.send('J');report['boot_requested']=True
        print(json.dumps(report))
    finally:stream.close()

if __name__=='__main__':main()

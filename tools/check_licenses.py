#!/usr/bin/env python3
"""Check preserved source notices and optional pinned upstream checkouts."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parents[1]


def normalized(text):
    return '\n'.join(line.rstrip() for line in text.splitlines()).strip()


def check(manifest, root=ROOT, reference=None, idf=None, idf_c5=None, littlefs=None, monocypher=None, freertos=None):
    seen = set()
    for entry in manifest['files']:
        path = entry['path']
        if path in seen:
            raise ValueError('duplicate attributed file: ' + path)
        seen.add(path)
        raw = (root/path).read_bytes()
        if entry.get('vendored_sha256'):
            if hashlib.sha256(raw.replace(b'\r\n',b'\n')).hexdigest()!=entry['vendored_sha256']:
                raise ValueError('pinned vendored bytes changed: ' + path)
        text = normalized(raw.decode('utf-8'))
        for notice in [entry['notice'], entry.get('original_header'), *entry.get('additional_notices', []),
                       *[item['original_header'] for item in entry.get('related_sources', [])]]:
            if notice and normalized(notice) not in text:
                raise ValueError('missing original license notice: ' + path)
        if entry.get('origin')=='monocypher' and monocypher:
            pinned=json.loads((root/'docs/runtime/monocypher-upstream.json').read_text(encoding='utf-8'))
            if hashlib.sha512(monocypher.read_bytes()).hexdigest()!=pinned['archive_sha512']:
                raise ValueError('Monocypher release archive checksum differs')
            with tarfile.open(monocypher,'r:gz') as archive:
                member=archive.extractfile('monocypher-'+pinned['version']+'/'+entry['upstream'])
                if member is None or hashlib.sha256(member.read()).hexdigest()!=entry['upstream_sha256']:
                    raise ValueError('Monocypher release file differs: '+path)
        roots={'esp-idf':idf,'esp-idf-c5':idf_c5,'esp-idf-csi':idf_c5,'littlefs':littlefs,'monocypher':None,'freertos':freertos}
        checkout=roots.get(entry.get('origin'),reference)
        if checkout:
            original = (checkout/entry['upstream']).read_bytes()
            if entry.get('sha256_normalization') == 'LF':
                original = original.replace(b'\r\n', b'\n')
            if hashlib.sha256(original).hexdigest() != entry['upstream_sha256']:
                raise ValueError('pinned upstream bytes changed: ' + path)
        for related in entry.get('related_sources', []):
            related_root=roots.get(related.get('origin',entry.get('origin')),reference)
            if related_root:
                original=(related_root/related['upstream']).read_bytes()
                if related.get('sha256_normalization')=='LF':original=original.replace(b'\r\n',b'\n')
                if hashlib.sha256(original).hexdigest()!=related['upstream_sha256']:
                    raise ValueError('pinned secondary source changed: '+path)
    for entry in manifest.get('sdr', {}).get('files', []):
        path = entry['path']
        if path in seen:
            raise ValueError('duplicate attributed file: ' + path)
        seen.add(path)
        text = (root / path).read_text(encoding='utf-8')
        for notice in entry['notices']:
            if notice not in text:
                raise ValueError('missing SDR source notice: ' + path)
    if 'sdr' in manifest and not (root / 'licenses/GPL-3.0-only.txt').is_file():
        raise ValueError('missing SDR capture license')
    for name in ['LICENSE', 'licenses/Apache-2.0.txt']:
        if not (root/name).is_file():
            raise ValueError('missing complete license: ' + name)
    return len(seen)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path)
    parser.add_argument('--idf', type=Path)
    parser.add_argument('--idf-c5', type=Path, help='Pinned ESP-IDF 5.5.6 reference; never a build dependency')
    parser.add_argument('--littlefs',type=Path,help='Optional pinned LittleFS reference checkout')
    parser.add_argument('--freertos',type=Path,help='Optional pinned FreeRTOS-Kernel V11.1.0 checkout')
    parser.add_argument('--monocypher',type=Path,help='Optional exact Monocypher release tar.gz; never a build dependency')
    args = parser.parse_args()
    manifest = json.loads((ROOT/'docs/upstream-files.json').read_text(encoding='utf-8'))
    for checkout, revision in [(args.reference, manifest['commit']),
                               (args.idf, 'c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74'),
                               (args.idf_c5, '880a203ae603d08a94d06aa01e0d6761958e5e9e'),
                               (args.littlefs,'6cb4e86540eca0d9ba62500a298385c9d863c8be'),
                               (args.freertos,'dbf70559b27d39c1fdb68dfb9a32140b6a6777a0')]:
        if checkout:
            actual = subprocess.check_output(['git', '-c', 'safe.directory='+str(checkout.resolve()),
                                              '-C', str(checkout), 'rev-parse', 'HEAD'], text=True).strip()
            if actual != revision:
                raise ValueError('upstream checkout is not the pinned revision')
    print(f'{check(manifest, reference=args.reference, idf=args.idf, idf_c5=args.idf_c5,littlefs=args.littlefs,monocypher=args.monocypher,freertos=args.freertos)} source notices verified.')


if __name__ == '__main__':
    main()

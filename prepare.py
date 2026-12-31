"""Build the resource directory from an owner-provided ConsoleMods pack."""
import argparse
from pathlib import Path
import hashlib
import re
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parent
BUILD = ROOT/'xe-build'
DIST = ROOT/'xe-dist'
CA_URL = 'https://curl.se/ca/cacert-2026-12-03.pem'
CA_DIGEST = 'e356a5219f234da64b8589947e3a6f1ed9fc0906358c8d354d804bf3c0ff2f12'
PACK_DIGEST = '79d77975d1c70d473be76578c516edf000e0b38d3fe09714b626471d2ccccda2'
PREFIX = 'Hacked_Xefu_Pack/Compatibility/'
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('pack', type=Path, help='Hacked_Xefu_Pack.zip, 2026-10-10 standard release')
parser.add_argument('--ca', type=Path, help='Local copy of the pinned Mozilla CA bundle')
args = parser.parse_args()
if hashlib.sha256(args.pack.read_bytes()).hexdigest() != PACK_DIGEST:
    parser.error('Pack fingerprint differs. Review the release before changing its pinned digest.')
if args.ca:
    ca = args.ca.read_bytes()
else:
    with urllib.request.urlopen(CA_URL, timeout=30) as reply:
        ca = reply.read(1000000)
if hashlib.sha256(ca).hexdigest() != CA_DIGEST:
    parser.error('Unexpected CA bundle SHA-256')
with zipfile.ZipFile(args.pack) as archive:
    orig = {path[len(PREFIX):]: archive.read(path) for path in archive.namelist()
            if path.startswith(PREFIX) and not path.endswith('/')}
BUILD.mkdir(exist_ok=True)
DIST.mkdir(exist_ok=True)
C = DIST/'Cores'
C.mkdir(exist_ok=True)
names=['xefu','xefu2','xefu3','xefu5','xefu1_1','xefu6','xefu7','xefu7b','xefu2019','xefu2021a','xefu2021b','xefu2021c','config_loader_xefu7','xefutitle5','xefutitle6','xefutitle7','xefutitle7b','xefutitle2019','xefutitle2021','xbox']
header=['/* File fingerprints from the console owner’s original ConsoleMods ZIP. */','static const Asset assets[] = {']
for i,n in enumerate(names):
    file=n+'.xex'
    b=orig[file]
    (C/('%02d.bin'%i)).write_bytes(b)
    header.append('  {"%s",%d,{%s}},'%(file,len(b),','.join('0x%02x'%c for c in hashlib.sha256(b).digest())))
header.append('};')
(BUILD/'assets.h').write_text('\n'.join(header)+'\n',encoding='utf-8')
def blob(b):return hashlib.sha1(f'blob {len(b)}\0'.encode()+b).hexdigest()
profiles={k[8:]:v for k,v in orig.items() if re.fullmatch('Configs/[0-9A-Fa-f]{8}(_[0-9a-fA-F]{16})?\\.bin',k)}
assert len(profiles)==153
(DIST/'managed.txt').write_bytes(''.join(f'{blob(b)} {k}\n' for k,b in sorted(profiles.items())).encode('ascii'))
(DIST/'cacert.pem').write_bytes(ca)
lic = DIST/'Licenses'
lic.mkdir(exist_ok=True)
for path in (ROOT/'licenses').glob('*.txt'):
    (lic/path.name).write_bytes(path.read_bytes())
print(f'Prepared {len(names)} assets and {len(profiles)} managed profiles for local use.')

"""Create a public release with only the manager, preparation script and notices."""
import hashlib
from pathlib import Path
import re
import struct
import os
import zipfile

root = Path(__file__).resolve().parents[1]
out = root / 'release'
out.mkdir(exist_ok=True)
tag = os.getenv('GITHUB_REF_NAME', 'main')
if tag == 'main':
    tag = 'dev'
elif not re.fullmatch(r'v\d+\.\d+\.\d+', tag):
    raise SystemExit('Expected main or a vX.Y.Z tag')
xex = (root/'xe-dist/default.xex').read_bytes()
count = struct.unpack_from('>I', xex, 20)[0]
headers = dict(struct.iter_unpack('>II', xex[24:24+count*8]))
if (xex[:4] != b'XEX2' or headers[0x30000] != 0x61
        or xex[headers[0x40006]+12:headers[0x40006]+16] != bytes.fromhex('58464D47')):
    raise ValueError('Unexpected XEX title metadata')
bundle = out/f'XeFu-Manager-{tag}.zip'
with zipfile.ZipFile(bundle, 'w', compression=zipfile.ZIP_DEFLATED) as z:
    z.writestr('xe-dist/default.xex', xex)
    for n in ('README.md','prepare.py'):
        z.write(root/n, n)
    for p in sorted((root/'licenses').glob('*.txt')):
        z.write(p,'licenses/'+p.name)
with zipfile.ZipFile(bundle) as z:
    assert z.testzip() is None
    assert [n for n in z.namelist() if n.endswith(('.xex','.bin'))] == ['xe-dist/default.xex']
(out/'SHA256SUMS').write_text(hashlib.sha256(bundle.read_bytes()).hexdigest()+'  '+bundle.name+'\n')
with (root/'notes.md').open('a', encoding='utf-8') as f:
    f.write('\n## Installation\n\n'
            f'1. Download `{bundle.name}` from **Assets** and extract it.\n'
            '2. In the extracted folder, run `python3 prepare.py /path/to/Hacked_Xefu_Pack.zip` '
            'using your own compatible copy of `Hacked_Xefu_Pack.zip`.\n'
            '3. Copy the contents of `xe-dist` to the XeFu Manager folder on your Xbox 360.\n\n'
            '**Updating with the same pack and certificates?** Replace only `default.xex`.\n')

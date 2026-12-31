import ctypes as ct
from hashlib import sha1
import json
import os
from pathlib import Path
import re
import tempfile
import unittest
import zipfile

root = Path(__file__).parent.resolve()
lib = ct.CDLL(str(root.parent / 'xe-build/test-xe.so'))
count = ct.c_int.in_dll(lib, 'downloads')
cbtype = ct.CFUNCTYPE(None, ct.c_char_p, ct.c_int, ct.c_int)
lib.update_profiles.argtypes = [ct.c_char_p, cbtype, ct.c_char_p, ct.c_size_t]
lib.update_profiles.restype = ct.c_int
def make_data():
    values = {f'{i+0x10000000:08X}.bin': bytes([i])*136 for i in range(128)}
    values.update({f'30000001_{i:016x}.bin': bytes([i+128])*136 for i in range(25)})
    return values

data = make_data()
sha = '9'*40
head = json.dumps([{'sha':sha}]).encode()
tree = json.dumps({'sha':sha,'truncated':False,'tree':[
    {'type':'blob','mode':'100644','size':136,'path':'Configs/'+key,
     'sha':sha1(b'blob 136\x00'+value).hexdigest()} for key,value in data.items()]}).encode()
first, second, third = list(data)[:3]


def blob(content):
    return sha1(b'blob 136\x00' + content).hexdigest()


class NativeUpdate(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=root)
        self.addCleanup(tmp.cleanup)
        self.addCleanup(os.chdir, root)
        os.chdir(tmp.name)
        self.compat = Path.cwd() / 'Compatibility'
        self.configs = self.compat / 'Configs'
        self.configs.mkdir(parents=True)
        Path('head.json').write_bytes(head)
        Path('tree.json').write_bytes(tree)
        self.list = Path('managed.txt')
        self.pending = Path('pending.txt')
        self.list.write_text(''.join(f'{blob(b)} {n}\n' for n, b in data.items()))
        for n,b in data.items():
            (self.configs / n).write_bytes(b)
        count.value = 0

    def sync(self, expect=0, hook=lambda s: None):
        output = ct.create_string_buffer(80)
        progress = cbtype(lambda s, i, n: hook(s.decode()))
        result = lib.update_profiles(bytes(self.compat), progress, output, len(output))
        status = output.value.decode()
        self.assertEqual(result, expect, status)
        self.assertLessEqual(len(status), 58)
        return status

    def change(self, name=first):
        t = json.loads(Path('tree.json').read_bytes())
        payload = bytes(v ^ 42 for v in data[name])
        next(f for f in t['tree'] if f['path'] == 'Configs/' + name)['sha'] = blob(payload)
        Path('tree.json').write_text(json.dumps(t))
        Path(name).write_bytes(payload)
        return payload

    def test_exact_snapshot(self):
        self.assertEqual(len(data), 153)
        self.assertIn('Updated 0. Custom kept 0.', self.sync())
        self.assertEqual(count.value, 0)
        self.assertFalse(Path('Backups').exists())

    def test_changed_new_custom_and_missing(self):
        payload = self.change()
        (self.configs / second).write_bytes(b'x' * 136)
        (self.configs / third).unlink()
        Path(third).write_bytes(data[third])
        self.list.write_text(self.list.read_text().replace(f'{blob(data[third])} {third}\n', ''))
        self.assertIn('Updated 2. Custom kept 1.', self.sync())
        self.assertEqual(count.value, 2)
        self.assertEqual((Path('Backups') / blob(data[first]) / first).read_bytes(), data[first])
        self.assertEqual((self.configs / first).read_bytes(), payload)
        self.assertEqual((self.configs / second).read_bytes(), b'x' * 136)
        self.assertEqual((self.configs / third).read_bytes(), data[third])
        self.assertIn('Updated 0. Custom kept 1.', self.sync())
        self.assertEqual(count.value, 2)

    def test_bad_hash_or_bad_size_does_not_write(self):
        self.change()
        self.change(second)
        for bad in (b'z'*136, b'z'*137, b''):
            Path(second).write_bytes(bad)
            self.sync(-1)
            self.assertFalse(self.pending.exists())
            self.assertFalse(Path('Backups').exists())
            self.assertEqual((self.configs / first).read_bytes(), data[first])

    def test_truncation_or_network_error(self):
        t = json.loads(tree)
        t['truncated'] = True
        Path('tree.json').write_text(json.dumps(t))
        self.assertIn('incomplete', self.sync(-1))
        Path('tree.json').unlink()
        self.assertIn('request failed', self.sync(-1))
        self.assertFalse(self.pending.exists())

    def test_race_and_recover_pending(self):
        payload = self.change()
        self.change(second)
        def intervene(s):
            if 'Installing' in s:
                (self.configs / second).write_bytes(b'local')
        self.assertIn('Retry', self.sync(-1, intervene))
        self.assertTrue(self.pending.exists())
        self.assertEqual((self.configs / first).read_bytes(), payload)
        self.assertEqual((self.configs / second).read_bytes(), b'local')
        self.assertIn('Updated 0. Custom kept 1.', self.sync())
        self.assertFalse(self.pending.exists())
        self.assertIn(blob(payload), self.list.read_text())
        self.assertIn(blob(data[second]), self.list.read_text())

    def test_old_profile_and_unmanaged_left_untouched(self):
        t = json.loads(tree)
        t['tree'] = [f for f in t['tree'] if f['path'] != 'Configs/' + first]
        Path('tree.json').write_text(json.dumps(t))
        self.list.write_text(self.list.read_text().replace(f'{blob(data[second])} {second}\n', ''))
        self.change(second)
        self.assertIn('Updated 0. Custom kept 1.', self.sync())
        self.assertEqual((self.configs / first).read_bytes(), data[first])
        self.assertEqual((self.configs / second).read_bytes(), data[second])
        self.assertEqual(count.value, 0)


unittest.main(verbosity=2)

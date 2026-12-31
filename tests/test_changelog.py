import os
from pathlib import Path
import subprocess
import sys
import tempfile

work = Path(__file__).parent.resolve()
script = work.parent / 'tools/changelog.py'
with tempfile.TemporaryDirectory() as temp:
    env = dict(os.environ, GITHUB_REPOSITORY='testing/project')
    def run(*cmd):
        return subprocess.check_output(cmd,cwd=temp,env=env,encoding='utf-8')
    def git(*args):
        return run('git','-c','user.name=Dummy','-c','user.email=test@localhost',
                   '-c','commit.gpgsign=false','-c','tag.gpgsign=false',*args)
    def add(name, message='[$bad](file://) @dummy token=hidden123 <a> user@mail.test'):
        path=Path(temp)/name
        path.parent.mkdir(exist_ok=True,parents=True)
        path.write_text('foo')
        git('add','--',name)
        git('commit','-qm',message)
        return git('rev-parse','HEAD').strip()
    def notes():
        s=run(sys.executable,'-B',str(script))
        assert s.isascii()
        assert not any(word in s for word in ('@','hidden123','file://','<a>', 'Dummy'))
        return s
    git('init','-qb','main')
    first=add('README.md')
    git('tag','dev')
    assert first in notes() and 'All changes to date' in notes()
    git('tag','-a','v1.0.0','-m','release')
    second=add('src/update.c','Retry after a timeout')
    git('tag','v1.1.0-rc')
    third=add('tests/@dummy_token=hidden123.txt')
    git('tag','v1.1.0')
    s=notes()
    assert 'v1.0.0' in s and first not in s and second in s and third in s
    assert 'Retry after a timeout' in s and 'Offline tests' in s
    last=add('src/main.c','Internal change\n\nRelease-note: Text now fits on 640x480 displays.')
    s=notes()
    assert 'v1.1.0' in s and last in s and third not in s and second not in s
    assert 'Text now fits on 640x480 displays.' in s and 'Internal change' not in s
    add('src/screen.c','private.service.local 192.0.2.1')
    s=notes()
    assert 'private.service.local' not in s and '192.0.2.1' not in s
    legacy_subject = chr(0x041A) + chr(0x043E) + chr(0x0434)
    legacy = add('src/core.c', legacy_subject)
    s = notes()
    assert legacy in s and legacy_subject not in s and 'XeFu core selection and recovery' in s
    add('src/drive.c', 'Internal details\n\nRelease-note: Password hidden123')
    s = notes()
    assert 'Internal details' not in s and 'Access to the compatibility partition' in s
    print('PASS: dev builds, release boundaries, annotated tags, summaries and English fallbacks')

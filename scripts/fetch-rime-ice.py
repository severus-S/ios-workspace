"""只准备固定版本词库，不调用上游安装脚本或接触用户已有输入法。"""
from pathlib import Path
import json
import shutil
import urllib.request
import zipfile

root = Path(__file__).resolve().parent.parent
lock = json.loads((root / 'native/frontend-lock.json').read_text(encoding='utf-8'))['rime_ice']
directory = root / 'work/rime-ice'
marker = directory / '.gray-upstream-commit'
if marker.exists():
    if marker.read_text().strip() != lock['commit']:
        raise RuntimeError('词库工作目录与锁定版本不一致')
else:
    archive = root / 'work/upstream/rime-ice.zip'
    temporary = archive.with_suffix('.download')
    urllib.request.urlretrieve('https://codeload.github.com/iDvel/rime-ice/zip/' + lock['commit'], temporary)
    temporary.replace(archive)
    directory.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive) as bundle:
        prefix = 'rime-ice-' + lock['commit'] + '/'
        for member in bundle.infolist():
            if member.is_dir() or not member.filename.startswith(prefix):
                continue
            relative = Path(member.filename[len(prefix):])
            destination = (directory / relative).resolve()
            if not destination.is_relative_to(directory.resolve()):
                raise RuntimeError('上游压缩包路径无效')
            destination.parent.mkdir(parents=True, exist_ok=True)
            with bundle.open(member) as source, destination.open('wb') as target:
                shutil.copyfileobj(source, target)
    marker.write_text(lock['commit']+'\n')
print('Rime Ice ready: ' + lock['commit'])

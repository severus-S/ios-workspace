"""获取已确认的模型制品，校验失败时不替换可用文件。"""
import hashlib
import json
from pathlib import Path
import urllib.request

root = Path(__file__).resolve().parent.parent
model = json.loads((root / 'internal/localmodel/catalog.json').read_text(encoding='utf-8'))
directory = root / 'work/upstream/local-model'
directory.mkdir(parents=True, exist_ok=True)
target = directory / model['filename']
def digest(path):
    checksum = hashlib.sha256()
    with path.open('rb') as source:
        while chunk := source.read(4*1024*1024): checksum.update(chunk)
    return checksum.hexdigest()
if not target.exists():
    temporary = target.with_suffix('.download')
    with urllib.request.urlopen(model['url'], timeout=60) as response, temporary.open('wb') as destination:
        while chunk := response.read(4*1024*1024): destination.write(chunk)
    if temporary.stat().st_size != model['size'] or digest(temporary) != model['sha256']:
        raise RuntimeError('模型制品与锁定校验值不符')
    temporary.replace(target)
if target.stat().st_size != model['size'] or digest(target) != model['sha256']:
    raise RuntimeError('本地模型校验失败')
license_file = directory / 'RIME-LMDG-CC-BY-4.0.txt'
if not license_file.exists(): urllib.request.urlretrieve(model['license_url'], license_file)
print('Wanxiang LTS verified: '+model['sha256'], flush=True)

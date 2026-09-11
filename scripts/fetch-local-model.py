"""获取官方 LTS 当前附件，校验失败时不替换已有模型。"""
import hashlib
import json
from pathlib import Path
import urllib.request

root = Path(__file__).resolve().parent.parent
model = json.loads((root / 'internal/localmodel/catalog.json').read_text(encoding='utf-8'))
request = urllib.request.Request(model['release_api'], headers={'Accept': 'application/vnd.github+json', 'User-Agent': 'Gray-IME/0.1'})
with urllib.request.urlopen(request, timeout=15) as response:
    release = json.load(response)
asset = next(item for item in release['assets'] if item['name'] == model['filename'])
digest_value = asset.get('digest') or ''
if release['tag_name'] != model['release_tag'] or asset['state'] != 'uploaded' or asset['browser_download_url'] != model['url'] or asset['size'] <= 0 or not digest_value.startswith('sha256:'):
    raise RuntimeError('官方模型附件信息不完整')
checksum = digest_value.removeprefix('sha256:')
if len(checksum) != 64 or len(bytes.fromhex(checksum)) != 32:
    raise RuntimeError('官方模型缺少有效的 SHA-256')
model.update(size=asset['size'], sha256=checksum.lower(), asset_id=asset['id'])
directory = root / 'work/upstream/local-model'
directory.mkdir(parents=True, exist_ok=True)
target = directory / model['filename']
def digest(path):
    checksum = hashlib.sha256()
    with path.open('rb') as source:
        while chunk := source.read(4*1024*1024): checksum.update(chunk)
    return checksum.hexdigest()
if not target.exists() or target.stat().st_size != model['size'] or digest(target) != model['sha256']:
    temporary = target.with_suffix('.download')
    with urllib.request.urlopen(model['url'], timeout=60) as response, temporary.open('wb') as destination:
        while chunk := response.read(4*1024*1024): destination.write(chunk)
    if temporary.stat().st_size != model['size'] or digest(temporary) != model['sha256']:
        raise RuntimeError('模型制品与官方发布的校验值不符')
    temporary.replace(target)
if target.stat().st_size != model['size'] or digest(target) != model['sha256']:
    raise RuntimeError('本地模型校验失败')
license_file = directory / 'RIME-LMDG-CC-BY-4.0.txt'
if not license_file.exists(): urllib.request.urlretrieve(model['license_url'], license_file)
print('Wanxiang LTS verified: '+model['sha256'], flush=True)

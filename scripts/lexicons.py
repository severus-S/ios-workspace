"""准备固定版本的公开补充词库，保留源文件并记录清洗数量。"""
import hashlib
import json
from pathlib import Path
import re
import urllib.request

import yaml

ROOT = Path(__file__).resolve().parent.parent


def prepare_lexicons(destination):
    catalog = json.loads((ROOT / 'rime/lexicons.lock.json').read_text(encoding='utf-8'))
    cache = ROOT / 'work/dictionaries'
    cache.mkdir(parents=True, exist_ok=True)
    report = []
    for source in catalog:
        original = cache / (source['id'] + '.dict.yaml')
        if not original.exists():
            temporary = original.with_suffix('.download')
            with urllib.request.urlopen(source['url'], timeout=60) as response:
                temporary.write_bytes(response.read())
            verify_source(temporary, source)
            temporary.replace(original)
        verify_source(original, source)
        header, body = original.read_text(encoding='utf-8-sig').split('...\n', 1)
        metadata = yaml.safe_load(header)
        if metadata['name'] != source['id']:
            raise ValueError('补充词库名称与锁定来源不一致')
        metadata['version'] = source['version']
        seen, entries, skipped, duplicates = set(), [], 0, 0
        for row in body.splitlines():
            if not row.strip() or row.startswith('#'):
                continue
            fields = row.split('\t')
            # 上游百科含有纯标点等空编码记录，不将它们交给 Rime 推测读音。
            if len(fields) not in (2, 3) or not fields[0] or not re.fullmatch(r'[a-z]+(?: [a-z]+)*', fields[1]):
                skipped += 1
                continue
            key = tuple(fields[:2])
            if key in seen:
                duplicates += 1
                continue
            seen.add(key)
            entries.append(row)
        preamble = f"# 来源：{source['repository']}\n# 原始文件：{source['url']}\n# 数据许可：{source['license']}\n# 修改：移除空或无效编码及重复的词条与读音组合，保留其余读音和词频。\n"
        (destination / (source['id'] + '.dict.yaml')).write_text(
            preamble + '---\n' + yaml.safe_dump(metadata, allow_unicode=True, sort_keys=False)
            + '...\n' + '\n'.join(entries) + '\n', encoding='utf-8')
        report.append({**source, 'entries': len(entries), 'invalid_rows': skipped, 'duplicate_rows': duplicates})
    (destination / 'gray_lexicons.sources.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print('补充词库：' + ', '.join(f"{item['id']}={item['entries']}" for item in report))


def verify_source(path, source):
    if path.stat().st_size != source['size'] or hashlib.sha256(path.read_bytes()).hexdigest() != source['sha256']:
        raise ValueError('补充词库校验失败：' + source['id'])

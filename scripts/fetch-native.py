"""下载固定版本的原生依赖，所有内容保存在项目的 work 目录。"""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import urllib.request

root = Path(__file__).resolve().parent.parent
work = root / "work" / "upstream"
work.mkdir(parents=True, exist_ok=True)
lock = json.loads((root / "native" / "upstream.json").read_text(encoding="utf-8"))


def fetch(item, destination):
    if not destination.exists():
        temporary = destination.with_suffix(destination.suffix + ".download")
        urllib.request.urlretrieve(item["url"], temporary)
        if hashlib.sha256(temporary.read_bytes()).hexdigest() != item["sha256"]:
            raise RuntimeError("下载校验失败：" + destination.name)
        temporary.replace(destination)
    if hashlib.sha256(destination.read_bytes()).hexdigest() != item["sha256"]:
        raise RuntimeError("本地依赖校验失败：" + destination.name)


archive = work / "rime-1.17.0-msvc-x64.7z"
fetch(lock["librime"], archive)
fetch(lock["nlohmann_json"], work / "json.hpp")
extractor = shutil.which("7z")
if not extractor:
    raise RuntimeError("需要 7-Zip 命令行工具")
subprocess.run([extractor, "x", str(archive), "-o" + str(work / "rime"), "-y"], check=True, stdout=subprocess.DEVNULL)
print("已准备 librime 1.17.0 和 nlohmann/json 3.12.0，SHA-256 校验通过。")

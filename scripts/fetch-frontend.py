"""准备前端源码和固定版本依赖，不运行上游安装或退出服务命令。"""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import urllib.request

root = Path(__file__).resolve().parent.parent
lock = json.loads((root / "native/frontend-lock.json").read_text(encoding="utf-8"))
work = root / "work"
upstream = work / "upstream"
upstream.mkdir(parents=True, exist_ok=True)
weasel = work / "weasel"
if not (weasel / ".git").exists():
    subprocess.run(["git", "clone", "--filter=blob:none", "--no-checkout", lock["weasel"]["url"], str(weasel)], check=True)
    subprocess.run(["git", "-C", str(weasel), "checkout", lock["weasel"]["commit"]], check=True)
commit = subprocess.check_output(["git", "-C", str(weasel), "rev-parse", "HEAD"], text=True).strip()
if commit != lock["weasel"]["commit"]:
    raise RuntimeError("工作目录中的小狼毫版本与锁定版本不同")
patch = root / "native/weasel.patch"
if patch.exists():
    command = ["git", "-C", str(weasel), "apply"]
    applied = subprocess.run(command + ["--reverse", "--check", str(patch)], capture_output=True).returncode == 0
    if not applied:
        subprocess.run(command + ["--check", str(patch)], check=True)
        subprocess.run(command + [str(patch)], check=True)

archive = upstream / "boost_1_84_0.7z"
if not archive.exists():
    print("正在下载 Boost 1.84.0...", flush=True)
    temporary = archive.with_suffix(".download")
    urllib.request.urlretrieve(lock["boost"]["url"], temporary)
    if hashlib.sha256(temporary.read_bytes()).hexdigest() != lock["boost"]["sha256"]:
        raise RuntimeError("Boost 下载校验失败")
    temporary.replace(archive)
if hashlib.sha256(archive.read_bytes()).hexdigest() != lock["boost"]["sha256"]:
    raise RuntimeError("Boost 文件校验失败")
if not (upstream / "boost_1_84_0/boost/version.hpp").exists():
    print("正在解压 Boost...", flush=True)
    subprocess.run([shutil.which("7z"), "x", str(archive), "-o"+str(upstream), "-y"], check=True, stdout=subprocess.DEVNULL)

include = weasel / "librime/include"
include.mkdir(parents=True, exist_ok=True)
for header in (upstream / "rime/dist/include").glob("*.h"):
    shutil.copy2(header, include / header.name)
shutil.copy2(upstream / "rime/dist/lib/rime.lib", weasel / "lib64/rime.lib")
shutil.copy2(upstream / "rime/dist/lib/rime.dll", weasel / "output/rime.dll")
properties = (weasel / "weasel.props.template").read_text(encoding="utf-8-sig")
version = (root / "VERSION").read_text(encoding="utf-8").strip()
major, minor, patch_version = version.split(".")
values = {
    "BOOST_ROOT": str(upstream / "boost_1_84_0"), "PLATFORM_TOOLSET": "v143",
    "VERSION_MAJOR": major, "VERSION_MINOR": minor, "VERSION_PATCH": patch_version,
    "PRODUCT_VERSION": version + ".0", "FILE_VERSION": version + ".0",
}
for key, value in values.items():
    properties = properties.replace("$"+key, value)
(weasel / "weasel.props").write_text(properties, encoding="utf-8")
print("前端源码与依赖准备完成。", flush=True)

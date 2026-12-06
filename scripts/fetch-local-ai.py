"""Fetch and verify local ranking models and the Windows x64 runtime."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import urllib.request
import zipfile

root = Path(__file__).resolve().parents[1]
work = root / "work"
assets = work / "local-ai"
runtime = assets / "runtime"
releases = json.loads((root / "internal/localrank/models.json").read_text(encoding="utf-8"))
cpu_url = "https://files.pythonhosted.org/packages/3a/db/1b4a62e23183a0c3fe441782462c0ede9a2a65c6bbffb9582fab7c7a0d38/onnxruntime-1.23.2-cp311-cp311-win_amd64.whl"
cpu_digest = "902c756d8b633ce0dedd889b7c08459433fbcf35e9c38d1c03ddc020f0648c6e"
gpu_url = "https://files.pythonhosted.org/packages/a9/5c/dba7c009e73dcce02e7f714574345b5e607c5c75510eb8d7bef682b45e5d/onnxruntime_gpu-1.23.2-cp311-cp311-win_amd64.whl"
gpu_digest = "054282614c2fc9a4a27d74242afbae706a410f1f63cc35bc72f99709029a5ba4"
compiler = "llvm-mingw-20261202-ucrt-x86_64"
compiler_url = "https://github.com/mstorsjo/llvm-mingw/releases/download/20261202/" + compiler + ".zip"
compiler_digest = "89853ceeae5863c9e69b13576d0da910b586aff5b250a3a4c2951cd71b497158"


def digest(path):
    with path.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def fetch(url, target, expected):
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.is_file() and digest(target) == expected:
        return
    print("Fetching", target.name, flush=True)
    with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as temporary:
        name = Path(temporary.name)
        try:
            with urllib.request.urlopen(url, timeout=60) as response:
                shutil.copyfileobj(response, temporary)
            temporary.close()
            if digest(name) != expected:
                raise RuntimeError("SHA-256 mismatch: " + target.name)
            name.replace(target)
        finally:
            temporary.close()
            name.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gpu", action="store_true", help="Stage the optional CUDA-capable ORT build. NVIDIA CUDA 12 and cuDNN 9 runtime DLLs are separate.")
    parser.add_argument("--compiler-only", action="store_true")
    args = parser.parse_args()
    if args.compiler_only:
        # CI can use a preinstalled x64 GNU C compiler through CC.
        if not (work / compiler / "bin/x86_64-w64-mingw32-clang.exe").exists():
            archive = work / "llvm-mingw.zip"
            fetch(compiler_url, archive, compiler_digest)
            subprocess.run(["7z", "x", str(archive), "-o" + str(work), "-y", "-bso0"], check=True)
        return
    for model, release in releases.items():
        source = f"https://huggingface.co/msime/pinyin-ime-keystroke-reranker-{model}/resolve/{release['revision']}/"
        for filename, expected in release["files"].items():
            fetch(source + filename, assets / model / filename, expected)
    wheel = work / ("onnxruntime-gpu.whl" if args.gpu else "onnxruntime.whl")
    fetch(gpu_url if args.gpu else cpu_url, wheel, gpu_digest if args.gpu else cpu_digest)
    runtime.mkdir(parents=True, exist_ok=True)
    files = ["capi/onnxruntime.dll", "capi/onnxruntime_providers_shared.dll", "LICENSE", "ThirdPartyNotices.txt"]
    cuda = "capi/onnxruntime_providers_cuda.dll"
    if args.gpu:
        files.append(cuda)
    else:
        (runtime / Path(cuda).name).unlink(missing_ok=True)
    with zipfile.ZipFile(wheel) as zf:
        for member in files:
            (runtime / Path(member).name).write_bytes(zf.read("onnxruntime/" + member))
    (runtime / "version.txt").write_text("ONNX Runtime 1.23.2\n" + ("CUDA build\n" if args.gpu else "CPU build\n"), encoding="utf-8")


if __name__ == "__main__":
    main()

$env:CGO_ENABLED = '1'
if (-not $env:CC) {
    if (Get-Command gcc.exe -ErrorAction SilentlyContinue) {
        $env:CC = 'gcc'
    } else {
        & python (Join-Path $PSScriptRoot 'fetch-local-ai.py') --compiler-only
        if ($LASTEXITCODE -ne 0) { throw 'LLVM MinGW preparation failed' }
        $compiler = Join-Path $grayRoot 'work/llvm-mingw-20261202-ucrt-x86_64/bin'
        $env:Path = "$compiler;$env:Path"
        $env:CC = 'x86_64-w64-mingw32-clang'
    }
}

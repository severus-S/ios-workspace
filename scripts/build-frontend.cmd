@echo off
setlocal
cd /d "%~dp0.."
set "GRAY_ROOT=%CD%"
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.ATL -property installationPath`) do set "GRAY_VS=%%i"
if not defined GRAY_VS exit /b 1
call "%GRAY_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%GRAY_ROOT%\work\weasel"
msbuild.exe weasel.sln /m:4 /t:WeaselServer,WeaselTSF,WeaselDeployer /p:Configuration=Release /p:Platform=x64 /p:WindowsTargetPlatformVersion=10.0.26100.0 /v:minimal /nologo
if errorlevel 1 exit /b 1
msbuild.exe weasel.sln /m:4 /t:WeaselTSF /p:Configuration=Release /p:Platform=Win32 /p:WindowsTargetPlatformVersion=10.0.26100.0 /v:minimal /nologo
exit /b %errorlevel%

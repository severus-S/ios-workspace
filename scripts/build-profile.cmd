@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "GRAY_VS=%%i"
if not defined GRAY_VS exit /b 1
call "%GRAY_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /MT /W4 /DUNICODE /D_UNICODE /DNOMINMAX /Iwork\upstream /Febuild\gray-profile.exe /Fobuild\ native\windows\profile.cpp native\windows\platform.cpp /link ole32.lib uuid.lib advapi32.lib shell32.lib user32.lib
exit /b %errorlevel%

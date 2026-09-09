@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "GRAY_VS=%%i"
if not defined GRAY_VS exit /b 1
call "%GRAY_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /MD /W4 /DWIN32_LEAN_AND_MEAN /DNOMINMAX /Iwork\upstream /Iwork\upstream\rime\dist\include /Febuild\gray-rime-probe.exe /Fobuild\ native\probe.cpp native\rime_host.cpp native\pipe_client.cpp /link /LIBPATH:work\upstream\rime\dist\lib rime.lib user32.lib
if errorlevel 1 exit /b 1
copy /y work\upstream\rime\dist\lib\rime.dll build\rime.dll >nul
exit /b %errorlevel%

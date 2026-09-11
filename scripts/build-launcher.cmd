@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.ATL -property installationPath`) do set "GRAY_VS=%%i"
if not defined GRAY_VS exit /b 1
call "%GRAY_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /MT /W4 /DNOMINMAX /DUNICODE /D_UNICODE /Febuild\gray-launch-current.exe /Fobuild\ native\windows\launch_current.cpp /link /SUBSYSTEM:WINDOWS advapi32.lib user32.lib
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /MT /W4 /DNOMINMAX /DUNICODE /D_UNICODE /Febuild\gray-desktop.exe /Fobuild\ native\windows\desktop_launch.cpp /link /SUBSYSTEM:WINDOWS shell32.lib ole32.lib oleaut32.lib uuid.lib advapi32.lib user32.lib
exit /b %errorlevel%

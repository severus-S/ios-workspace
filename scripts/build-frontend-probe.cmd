@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.ATL -property installationPath`) do set "GRAY_VS=%%i"
if not defined GRAY_VS exit /b 1
call "%GRAY_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /MT /W4 /DUNICODE /D_UNICODE /DNOMINMAX /D_WIN32_WINNT=0x0A00 /Iwork\upstream /Iwork\upstream\boost_1_84_0 /Iwork\weasel\include /Inative /Febuild\gray-frontend-probe.exe /Fobuild\ native\frontend_probe.cpp native\windows\platform.cpp native\windows\assist_task.cpp native\windows\tsf_probe.cpp /link /LIBPATH:work\upstream\boost_1_84_0\stage\lib work\weasel\msbuild\Release\x64\WeaselIPC.lib user32.lib gdi32.lib gdiplus.lib advapi32.lib shell32.lib ole32.lib oleaut32.lib uuid.lib
exit /b %errorlevel%


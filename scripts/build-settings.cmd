@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "GRAY_VS=%%i"
if not defined GRAY_VS exit /b 1
call "%GRAY_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /MT /W4 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX /Iwork\upstream /Iwork\upstream\boost_1_84_0 /Iwork\weasel\include /Inative /Febuild\gray-settings.exe /Fobuild\ native\settings\settings.cpp native\windows\platform.cpp native\windows\assist_task.cpp /link /SUBSYSTEM:WINDOWS /LIBPATH:work\upstream\boost_1_84_0\stage\lib work\weasel\msbuild\Release\x64\WeaselIPC.lib user32.lib gdi32.lib shell32.lib ole32.lib uuid.lib advapi32.lib comctl32.lib dwmapi.lib uxtheme.lib
exit /b %errorlevel%

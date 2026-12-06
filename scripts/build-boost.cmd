@echo off
setlocal
cd /d "%~dp0.."
set "GRAY_ROOT=%CD%"
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.ATL -property installationPath`) do set "GRAY_VS=%%i"
if not defined GRAY_VS exit /b 1
call "%GRAY_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%GRAY_ROOT%\work\upstream\boost_1_84_0"
if defined GRAY_BOOST_CI_CACHE if exist stage\lib\.gray-boost-built exit /b 0
if not exist b2.exe call bootstrap.bat
if errorlevel 1 exit /b 1
> project-config.jam echo using msvc : 14.3 : "%VCToolsInstallDir:\=/%bin/Hostx64/x64/cl.exe" : ^<setup^>"%GRAY_VS:\=/%/VC/Auxiliary/Build/vcvarsall.bat" ^<rewrite-setup-scripts^>off ;
for %%a in (64 32) do (
  b2.exe -j4 toolset=msvc-14.3 architecture=x86 windows-api=desktop variant=release link=static runtime-link=static address-model=%%a threading=multi --with-thread --with-serialization --with-filesystem --with-regex --with-system --with-chrono --with-date_time stage
  if errorlevel 1 exit /b 1
)
if defined GRAY_BOOST_CI_CACHE > stage\lib\.gray-boost-built echo Boost 1.84.0 v143 x86 and x64

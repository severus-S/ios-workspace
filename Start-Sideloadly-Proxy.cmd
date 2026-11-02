@echo off
setlocal
rem Process-only proxy for the installed Sideloadly. No registry changes.
set "IOS_SIDELOAD_APP=%LOCALAPPDATA%\Sideloadly\sideloadly.exe"
if not exist "%IOS_SIDELOAD_APP%" (
  echo Sideloadly executable not found at the standard user installation path.
  pause
  exit /b 1
)
set "HTTP_PROXY=http://127.0.0.1:7897"
set "HTTPS_PROXY=http://127.0.0.1:7897"
set "ALL_PROXY=http://127.0.0.1:7897"
set "NO_PROXY=localhost,127.0.0.1,::1,10.0.0.0/8,172.16.0.0/12,192.168.0.0/16,169.254.0.0/16,fe80::/10,fc00::/7,.local"
if /i "%~1"=="--check" (
  echo Installed executable found. Proxy endpoint: http://127.0.0.1:7897
  echo Local and private-network addresses bypass the proxy.
  echo Check only: no application launched and no persistent settings changed.
  exit /b 0
)
start "" "%IOS_SIDELOAD_APP%"
endlocal

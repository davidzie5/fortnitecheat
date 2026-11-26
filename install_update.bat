@echo off
cd /d "%~dp0"
set "LATEST="
for %%F in (builds\fnware_v*.exe) do set "LATEST=%%F"
if "%LATEST%"=="" (
  echo No numbered build found in builds\.
  pause
  exit /b 1
)
echo Waiting for the running fnware.exe to exit...
:wait
tasklist /FI "IMAGENAME eq fnware.exe" 2>NUL | find /I "fnware.exe" >NUL
if not errorlevel 1 (
  ping -n 2 127.0.0.1 >NUL
  goto wait
)
move /Y "%LATEST%" "fnware.exe"
echo Installed %LATEST%. Starting fnware.exe...
start "" "fnware.exe"

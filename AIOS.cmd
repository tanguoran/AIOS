@echo off
setlocal
cd /d "%~dp0"
set "runtime=.cache\win\python"
if /i "%~1"=="setup" goto setup
if not exist "%runtime%\python.exe" (
  echo Run AIOS.cmd setup and then AIOS.cmd build all first.
  pause
  exit /b 1
)
"%runtime%\python.exe" -X utf8 tools\cross\dev.py %*
if errorlevel 1 goto fail
exit /b 0

:setup
if not exist ".cache\win" mkdir ".cache\win"
if not exist ".cache\win\python.zip" (
  curl.exe -fsSL --retry 3 "https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip" -o ".cache\win\python.zip.part" || goto fail
  ren ".cache\win\python.zip.part" python.zip || goto fail
)
certutil.exe -hashfile ".cache\win\python.zip" SHA256 | findstr.exe /i /x "4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3" >nul || goto fail
if not exist "%runtime%" mkdir "%runtime%"
tar.exe -xf ".cache\win\python.zip" -C "%runtime%" || goto fail
(
  echo python312.zip
  echo .
  echo ..\site
  echo ..\..\..\tools\cross
) > "%runtime%\python312._pth"
"%runtime%\python.exe" -X utf8 tools\cross\setup.py || goto fail
exit /b 0

:fail
echo AIOS command failed. See the message above.
if "%~1"=="" pause
exit /b 1

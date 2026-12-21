@echo off
setlocal
cd /d "%~dp0"
title AIOS - Display
call AIOS.cmd resolution choose
if errorlevel 1 (
  pause
  exit /b 1
)
pause

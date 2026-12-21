@echo off
setlocal
cd /d "%~dp0"
title AIOS - Orbit x86_64
call AIOS.cmd run x86_64 --orbit W
if errorlevel 1 (
  pause
  exit /b 1
)

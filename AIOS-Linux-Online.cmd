@echo off
setlocal
cd /d "%~dp0"
title AIOS - Linux apps online x86_64
call AIOS.cmd run-linux x86_64 --online %*
if errorlevel 1 (
  pause
  exit /b 1
)

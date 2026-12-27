@echo off
setlocal
cd /d "%~dp0"
title AIOS - Linux apps online aarch64
call AIOS.cmd run-linux aarch64 --online %*
if errorlevel 1 (
  pause
  exit /b 1
)

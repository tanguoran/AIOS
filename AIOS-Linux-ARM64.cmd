@echo off
setlocal
cd /d "%~dp0"
title AIOS - Linux apps ARM64
call AIOS.cmd run-linux aarch64 %*
if errorlevel 1 (
  pause
  exit /b 1
)

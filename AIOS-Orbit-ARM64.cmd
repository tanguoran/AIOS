@echo off
setlocal
cd /d "%~dp0"
title AIOS - Orbit aarch64
call AIOS.cmd run aarch64 --orbit W
if errorlevel 1 (
  pause
  exit /b 1
)

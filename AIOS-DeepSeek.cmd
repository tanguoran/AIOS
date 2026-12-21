@echo off
setlocal
cd /d "%~dp0"
title AIOS - DeepSeek Flash
call AIOS.cmd run --deepseek
if errorlevel 1 (
  pause
  exit /b 1
)

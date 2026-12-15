@echo off
rem Double-click: checks this PC and your phone, then builds iOS for it. Nothing is written to the phone.
title ios-hyper
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0ios-hyper.ps1" %*
echo.
pause

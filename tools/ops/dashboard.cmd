@echo off
rem Double-click: collect live player/server data and open the ops dashboard.
python -I "%~dp0dashboard.py" %*
if errorlevel 1 pause

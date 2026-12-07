@echo off
rem Double-click: start the live ops dashboard (http://127.0.0.1:8642/) and open it.
rem Leave this window open while you watch; close it to stop. If it is already running, this just opens it.
title SWBFO ops dashboard
python -I "%~dp0dashboard.py" %*
if errorlevel 1 pause

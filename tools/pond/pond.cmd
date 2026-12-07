@echo off
rem Double-click: open the Data Pond (http://127.0.0.1:8650/), the game's data live from game/.
rem Leave this window open while you browse; close it to stop. If it is already running, this just opens it.
title SWBFO Data Pond
python -I "%~dp0pond.py" %*
if errorlevel 1 pause

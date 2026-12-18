@echo off
rem Double-click: open the Roster Editor (http://127.0.0.1:8660/), which edits game/items/bot_roster.ini
rem and commits it to main for the next release. Leave this window open while you edit; close it to stop.
rem If it is already running, this just opens it.
title SWBFO Roster Editor
python -I "%~dp0roster.py" %*
if errorlevel 1 pause

@echo off
rem Opens the maker's window on a scenario (the unhurt body when none is named).
set "SCENARIO=%~1"
if "%SCENARIO%"=="" set "SCENARIO=%~dp0scenarios\blank.json"
start "" "%~dp0build-fast\Release\gore_maker.exe" open "%SCENARIO%"

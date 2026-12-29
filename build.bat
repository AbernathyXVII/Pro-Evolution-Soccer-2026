@echo off
rem Builds the game from your own disc image: double click this file, or drop the image on it. See README.md.
where py >nul 2>nul && set "python=py -3" || set "python=python"
%python% "%~dp0games\pes5\tools\build.py" "%~1"
if errorlevel 9009 echo Python is needed:  winget install Python.Python.3.13
echo.
pause

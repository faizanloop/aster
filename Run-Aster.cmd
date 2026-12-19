@echo off
setlocal
where py >nul 2>nul
if not errorlevel 1 (
    py -3 "%~dp0tools\run.py" %*
    exit /b
)
where python >nul 2>nul
if errorlevel 1 (
    echo Install Python 3.12 or newer, then run this launcher again.
    exit /b 1
)
python "%~dp0tools\run.py" %*
exit /b

@echo off
setlocal
cd /d "%~dp0.."
set "PYEXE="
python -c "import sys;raise SystemExit(0 if sys.version_info[0]==3 else 1)" >nul 2>nul
if not errorlevel 1 set "PYEXE=python"
if not defined PYEXE (
  py -3 -c "import sys" >nul 2>nul
  if not errorlevel 1 set "PYEXE=py -3"
)
if not defined PYEXE (
  echo.
  echo [ERROR] Python 3 not found. Install Python 3, or add it to PATH.
  pause
  exit /b 1
)
%PYEXE% "%~dp0push_info.py" --verify %*
if errorlevel 1 pause

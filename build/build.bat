@echo off
rem ==========================================================================
rem  51 SCALE - one-click build (Windows)
rem  Double-click this file. It builds BOTH screen wirings:
rem    out\scale.hex           = I2C version  (PCF8574 backpack)
rem    out\scale_parallel.hex  = parallel version (plug the LCD straight in)
rem  Requires SDCC (default: F:\sdcc) and Python 3.
rem  NOTE: keep this file pure ASCII. Chinese text here breaks the script.
rem ==========================================================================
setlocal

cd /d "%~dp0"

where python >nul 2>nul
if errorlevel 1 (
  echo [ERROR] Python not found in PATH.
  pause
  exit /b 1
)

python build.py --both
if errorlevel 1 (
  echo.
  echo BUILD FAILED - see the messages above.
  pause
  exit /b 1
)

echo.
echo BUILD OK
echo   I2C screen      : flash out\scale.hex
echo   parallel screen : flash out\scale_parallel.hex
echo   with STC-ISP (chip STC89C52RC, power off then on).
pause
exit /b 0

@echo off
setlocal
pushd "%~dp0..\.."
if /i "%~1"=="check" goto verify
"Bin\Server.exe" %*
goto done
:verify
powershell -NoProfile -ExecutionPolicy Bypass -File "Tests\Verify.ps1" -ServerOnly
:done
set "RC=%ERRORLEVEL%"
popd
exit /b %RC%

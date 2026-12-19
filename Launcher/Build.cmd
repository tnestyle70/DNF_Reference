@echo off
setlocal
pushd "%~dp0"
if not exist "..\Bin" mkdir "..\Bin"
set "CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if not exist "%CSC%" set "CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe"
"%CSC%" /nologo /codepage:65001 /target:winexe /platform:x64 /optimize+ /warn:4 /out:"..\Bin\Launcher.exe" /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:System.Web.Extensions.dll Launcher.cs
set "STATUS=%ERRORLEVEL%"
popd
exit /b %STATUS%

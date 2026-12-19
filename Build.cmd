@echo off
setlocal
pushd "%~dp0"
set "CFG=%~1"
if "%CFG%"=="" set "CFG=Release"
if /I not "%CFG%"=="Debug" if /I not "%CFG%"=="Release" exit /b 2
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.Component.MSBuild -property installationPath`) do set "VS=%%i"
if not exist "%VS%\MSBuild\Current\Bin\amd64\MSBuild.exe" exit /b 3
set "COOK=Bin\Cook.exe"
if /I "%CFG%"=="Debug" set "COOK=Bin\Debug\Cook.exe"
"%VS%\MSBuild\Current\Bin\amd64\MSBuild.exe" Tool\Default\Cook.vcxproj /nologo /m:4 /p:Configuration=%CFG% /p:Platform=x64 /v:minimal || exit /b 1
"%COOK%" paradox || exit /b 1
"%VS%\MSBuild\Current\Bin\amd64\MSBuild.exe" DNF_Reference.slnx /nologo /m:4 /p:Configuration=%CFG% /p:Platform=x64 /v:minimal || exit /b 1
if exist "Bin\Client.exe" if exist "Bin\ShaderFiles\Shader_VtxTex.cso" if exist "Bin\Engine.dll" "%COOK%" manifest
if errorlevel 1 exit /b 1
if /I "%CFG%"=="Release" "%COOK%" package
if errorlevel 1 exit /b 1
popd

@echo off
setlocal
cd /d "%~dp0"
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "msbuild="
for /f "usebackq tokens=*" %%i in (`"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find MSBuild\Current\Bin\MSBuild.exe`) do set "msbuild=%%i"
if not defined msbuild (
    echo Visual Studio 2022 with the C++ x86 build tools is required.
    exit /b 1
)
set "project=COI-Fix.vcxproj"
if /i "%~1"=="test" set "project=COI-Fix.sln"
"%msbuild%" "%project%" /nologo /v:minimal /p:Configuration=Release /p:Platform=Win32 || exit /b 1
if /i not "%~1"=="test" exit /b 0
build\test.exe "%~2" "%~dp0bin\dinput8.dll"
exit /b %errorlevel%

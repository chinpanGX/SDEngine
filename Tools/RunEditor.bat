@echo off
rem Builds Runtime.exe and Editor.exe, then starts the editor. ASCII only: cmd reads this file as the ANSI code page.
rem
rem Usage:   Tools\RunEditor.bat [Debug^|Release] [nobuild]
rem            nobuild ... skip the build and start the editor that is already built
rem Exit:    0 = editor started, 1 = build failed, 2 = build environment not found
rem
rem Editor.exe and Runtime.exe are separate processes (D-EDT-05). Both are built so that
rem they stay in the same output folder (Build\bin\<Configuration>). Only the editor is started.
rem This script does not run the tests. Use Tests\RunTests.bat for that.
setlocal EnableDelayedExpansion

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Debug"
set "NOBUILD=0"
if /i "%~2"=="nobuild" set "NOBUILD=1"

pushd "%~dp0.." || exit /b 2
set "ROOT=%CD%"
set "EDITOR=%ROOT%\Build\bin\%CONFIG%\Editor.exe"

if "%NOBUILD%"=="1" goto :start

rem ---- build environment ----
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSPATH="
if not exist "%VSWHERE%" goto :novs
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.ARM64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH goto :novs
call "%VSPATH%\VC\Auxiliary\Build\vcvarsarm64.bat" >nul 2>&1

rem ---- build ----
echo [1/3] Restore the C++ NuGet packages
msbuild "%ROOT%\Runtime\Runtime\Runtime.vcxproj" -t:Restore -p:RestorePackagesConfig=true -p:Configuration=%CONFIG% -p:Platform=ARM64 -v:q -nologo
if errorlevel 1 goto :buildfail

echo [2/3] Build Runtime.exe - %CONFIG%
msbuild "%ROOT%\Runtime\Runtime\Runtime.vcxproj" -p:Configuration=%CONFIG% -p:Platform=ARM64 -m -v:m -nologo
if errorlevel 1 goto :buildfail

echo [3/3] Build Editor.exe - %CONFIG%
dotnet build "%ROOT%\Editor\Editor\Editor.csproj" -c %CONFIG% -nologo -v:m
if errorlevel 1 goto :buildfail

:start
if not exist "%EDITOR%" goto :noexe
echo Start %EDITOR%
start "" /D "%ROOT%\Build\bin\%CONFIG%" "%EDITOR%"
popd
exit /b 0

:buildfail
echo [ERROR] Build failed. The editor was not started.
echo         If Editor.exe is still running, close it and try again.
popd
exit /b 1

:noexe
echo [ERROR] Not found: %EDITOR%
popd
exit /b 1

:novs
echo [ERROR] Visual Studio C++ tools not found - vswhere
popd
exit /b 2

@echo off
rem Runs all SDEngine tests in one go (D-TST-02). ASCII only: cmd reads this file as the ANSI code page.
rem
rem Usage:   Tests\RunTests.bat [Debug^|Release] [UI filter^|none] [noimages] [ARM64^|x64]
rem Output:  Build\test-results.txt (summary, one text file), Build\test-log.txt (full log)
rem          x64: everything (build output, results, logs) goes to Build\x64 and never overwrites the ARM64 output.
rem Exit:    0 = all passed, 1 = something failed, 2 = build environment not found
rem
rem Scope (.claude/rules/development-rules.md, section 4):
rem   L0 build       ... implemented (Debug Layer "0 errors" check starts with the D3D12 init, FR-RHI-01)
rem   L1 unit tests  ... implemented (C++: doctest, C#: xUnit)
rem   L2 UI automation ... implemented (C#: xUnit + FlaUI, starts the real Editor.exe). SKIP with a reason when there is no interactive desktop.
rem   L2 image tests ... implemented (Runtime.exe --compare-variants and pass timings, no golden images). The visual tests
rem                      (golden images, Tests\Images\Visual) run in Tools\Test-Images.ps1, D-TST-40.
rem   Environment    ... OS build (before the build) and RaytracingTier (Runtime.exe --print-environment, after its build), NFR-01.
rem                      Both lines are at the top of the result. Not met = the raytracing tests are SKIP with a reason.
rem
rem msbuild needs vcvarsarm64.bat (x64: vcvarsarm64_amd64.bat, cross-compiled on the ARM64 machine). dotnet build cannot build .vcxproj, so projects are
rem built one by one instead of building the whole solution.
setlocal EnableDelayedExpansion

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Debug"
rem 2nd argument: filter for the L2 UI automation (dotnet test --filter). "none" skips it (D-PH-33). Empty = run all.
set "UI_FILTER=%~2"
rem 3rd argument: "noimages" skips the L2 image tests (the scheduled tests run Debug and Release with it, D-PH-76, D-PH-77).
set "IMAGE_MODE=%~3"
rem 4th argument: build target, ARM64 (default) or x64. x64 runs on the ARM64 machine under emulation.
set "PLATFORM=%~4"
if "%PLATFORM%"=="" set "PLATFORM=ARM64"
if /i "%PLATFORM%"=="x64" set "PLATFORM=x64"
if /i "%PLATFORM%"=="ARM64" set "PLATFORM=ARM64"
if not "%PLATFORM%"=="x64" if not "%PLATFORM%"=="ARM64" echo [ERROR] unknown platform "%PLATFORM%" (ARM64 or x64) & exit /b 2
rem The ARM64 commands stay as they were: dotnet gets no platform argument, so its output folders do not move.
set "VCVARS=vcvarsarm64.bat"
set "DOTNET_PLATFORM="
if "%PLATFORM%"=="x64" set "VCVARS=vcvarsarm64_amd64.bat"
if "%PLATFORM%"=="x64" set "DOTNET_PLATFORM=-p:Platform=x64"

pushd "%~dp0.." || exit /b 2
set "ROOT=%CD%"
set "BUILD=%ROOT%\Build"
if "%PLATFORM%"=="x64" set "BUILD=%ROOT%\Build\x64"
set "OUT=%BUILD%\test-results.txt"
set "LOG=%BUILD%\test-log.txt"
if not exist "%BUILD%" mkdir "%BUILD%"

> "%OUT%" echo SDEngine RunTests  Configuration=%CONFIG%  Platform=%PLATFORM%  %DATE% %TIME%
> "%LOG%" echo SDEngine RunTests log
set "FAILED=0"
set "CPP_BUILD_OK=0"
set "CS_BUILD_OK=0"
set "UI_BUILD_OK=0"
set "UI_ALL_SKIPPED=0"
set "WINDOWS_TEST_BUILD_OK=0"
set "MD_BUILD_OK=0"
set "RUNTIME_BUILD_OK=0"
set "IMAGES_SKIPPED=0"
set "L2_SKIP=0"
set "L1_SKIP=0"
set "RT_SKIP_REASON="

rem ---- environment (NFR-01): Windows 11 here, RaytracingTier after the Runtime.exe build ----
rem A requirement that is not met makes the raytracing tests SKIP with a reason, never a FAIL of the whole run.
rem SDENGINE_FORCE_NO_RAYTRACING=1 forces the check to fail, to see the SKIP path on a machine that meets it.
set "OS_BUILD=0"
for /f "usebackq delims=" %%b in (`pwsh -NoProfile -Command "[Environment]::OSVersion.Version.Build"`) do set "OS_BUILD=%%b"
if !OS_BUILD! GEQ 22000 >> "%OUT%" echo [PASS] Environment: OS build !OS_BUILD! - Windows 11 (22000 or later)
if !OS_BUILD! LSS 22000 >> "%OUT%" echo [SKIP] Environment: OS build !OS_BUILD! - not Windows 11 (22000 or later), the raytracing tests are skipped
if !OS_BUILD! LSS 22000 set "RT_SKIP_REASON=OS build !OS_BUILD! is older than Windows 11 (22000)"

rem ---- build environment ----
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSPATH="
if not exist "%VSWHERE%" goto :novs
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.ARM64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH goto :novs
call "%VSPATH%\VC\Auxiliary\Build\%VCVARS%" >nul 2>&1

rem ---- restore the C++ NuGet packages (packages.config -> packages\, see NuGet.config) ----
>> "%LOG%" echo ===== restore C++ NuGet packages =====
msbuild "%ROOT%\Tests\Runtime.Tests\Runtime.Tests.vcxproj" -t:Restore -p:RestorePackagesConfig=true -p:Configuration=%CONFIG% -p:Platform=%PLATFORM% -v:m -nologo >> "%LOG%" 2>&1
call :record "L0 restore: C++ NuGet packages"

rem ---- L0 build ----
rem The C++ build time is written next to the result, to notice when builds get slower (D-ENG-36).
rem It is an incremental build unless Build\ was deleted first.
>> "%LOG%" echo ===== L0 C++ build: Runtime.Tests =====
call :stamp
msbuild "%ROOT%\Tests\Runtime.Tests\Runtime.Tests.vcxproj" -p:Configuration=%CONFIG% -p:Platform=%PLATFORM% -m -v:m -nologo >> "%LOG%" 2>&1
call :record "L0 C++ build: Runtime.Tests and its libraries" timed
if "!RC!"=="0" set "CPP_BUILD_OK=1"

>> "%LOG%" echo ===== L0 C++ build: Runtime.exe =====
call :stamp
msbuild "%ROOT%\Runtime\Runtime\Runtime.vcxproj" -p:Configuration=%CONFIG% -p:Platform=%PLATFORM% -m -v:m -nologo >> "%LOG%" 2>&1
call :record "L0 C++ build: Runtime.exe" timed
if "!RC!"=="0" set "RUNTIME_BUILD_OK=1"

rem ---- environment (NFR-01): RaytracingTier from the Runtime.exe just built ----
rem Runtime.exe --print-environment writes name=value lines. The result line goes right after the OS build line (line 3),
rem so the environment stays at the top of the result, before the build lines.
set "ENV_FILE=%BUILD%\environment.txt"
if exist "%ENV_FILE%" del "%ENV_FILE%"
set "ENV_adapter=unknown adapter"
set "ENV_raytracing_tier="
set "RT_TIER_VALUE=0"
if "!RUNTIME_BUILD_OK!"=="1" "%BUILD%\bin\%CONFIG%\Runtime.exe" --print-environment > "%ENV_FILE%" 2>> "%LOG%"
if exist "%ENV_FILE%" type "%ENV_FILE%" >> "%LOG%"
if exist "%ENV_FILE%" for /f "tokens=1,* delims==" %%a in ('%SystemRoot%\System32\findstr.exe /b /c:"adapter=" /c:"raytracing_tier=" "%BUILD%\environment.txt"') do set "ENV_%%a=%%b"
if defined ENV_raytracing_tier for /f "tokens=1,2 delims=." %%a in ("!ENV_raytracing_tier!") do set /a "RT_TIER_VALUE=%%a*10+%%b"
if not defined ENV_raytracing_tier set "ENV_raytracing_tier=unknown"
set "TIER_LINE=[PASS] Environment: RaytracingTier !ENV_raytracing_tier! - DXR Tier 1.1 or later (!ENV_adapter!)"
if !RT_TIER_VALUE! LSS 11 set "TIER_LINE=[SKIP] Environment: RaytracingTier !ENV_raytracing_tier! - not DXR Tier 1.1, the raytracing tests are skipped (!ENV_adapter!)"
if !RT_TIER_VALUE! LSS 11 if not defined RT_SKIP_REASON set "RT_SKIP_REASON=RaytracingTier !ENV_raytracing_tier! is below 1.1 (!ENV_adapter!)"
if not "!RUNTIME_BUILD_OK!"=="1" set "TIER_LINE=[SKIP] Environment: RaytracingTier unknown - Runtime.exe build failed, the raytracing tests are skipped"
if "%SDENGINE_FORCE_NO_RAYTRACING%"=="1" set "RT_SKIP_REASON=SDENGINE_FORCE_NO_RAYTRACING=1 forces the environment check to fail"
if "%SDENGINE_FORCE_NO_RAYTRACING%"=="1" set "TIER_LINE=[SKIP] Environment: RaytracingTier !ENV_raytracing_tier! - SDENGINE_FORCE_NO_RAYTRACING=1 forces the check to fail"
pwsh -NoProfile -Command "$l = [Collections.Generic.List[string]][IO.File]::ReadAllLines($env:OUT); $l.Insert(2, $env:TIER_LINE); [IO.File]::WriteAllLines($env:OUT, $l)" >> "%LOG%" 2>&1

rem ---- L0 C++ compiler warnings (D-ENG-44) ----
rem Our own code must build without warnings (warnings from External headers are turned off in Cpp.Common.props).
rem Only files compiled in this run are seen: an incremental build does not recompile unchanged files.
set "WARN_COUNT=0"
rem Call findstr by full path (no quotes needed, so for /f keeps the command intact). No pipe to "find": from Git Bash it can be GNU find.
for /f "delims=" %%l in ('%SystemRoot%\System32\findstr.exe /R /C:"warning C[0-9]" /C:"warning LNK[0-9]" "%LOG%"') do set /a WARN_COUNT+=1
if "!WARN_COUNT!"=="0" goto :nowarn
>> "%OUT%" echo [FAIL] L0 C++ compiler warnings - !WARN_COUNT! lines in %LOG%
set "FAILED=1"
goto :warndone
:nowarn
>> "%OUT%" echo [PASS] L0 C++ compiler warnings - none in the files compiled this run
:warndone

>> "%LOG%" echo ===== L0 C# build: Editor.Tests =====
dotnet build "%ROOT%\Tests\Editor.Tests\Editor.Tests.csproj" -c %CONFIG% %DOTNET_PLATFORM% -nologo -v:m >> "%LOG%" 2>&1
call :record "L0 C# build: Editor.Tests and Editor.Core"
if "!RC!"=="0" set "CS_BUILD_OK=1"

>> "%LOG%" echo ===== L0 C# build: Editor.exe =====
dotnet build "%ROOT%\Editor\Editor\Editor.csproj" -c %CONFIG% %DOTNET_PLATFORM% -nologo -v:m >> "%LOG%" 2>&1
call :record "L0 C# build: Editor.exe"

>> "%LOG%" echo ===== L0 C# build: Hub.exe =====
dotnet build "%ROOT%\Editor\Hub\Hub.csproj" -c %CONFIG% %DOTNET_PLATFORM% -nologo -v:m >> "%LOG%" 2>&1
call :record "L0 C# build: Hub.exe"

>> "%LOG%" echo ===== L0 C# build: Editor.UiTests =====
dotnet build "%ROOT%\Tests\Editor.UiTests\Editor.UiTests.csproj" -c %CONFIG% %DOTNET_PLATFORM% -nologo -v:m >> "%LOG%" 2>&1
call :record "L0 C# build: Editor.UiTests (builds Editor.exe first)"
if "!RC!"=="0" set "UI_BUILD_OK=1"

>> "%LOG%" echo ===== L0 C# build: Editor.Windows.Tests =====
dotnet build "%ROOT%\Tests\Editor.Windows.Tests\Editor.Windows.Tests.csproj" -c %CONFIG% %DOTNET_PLATFORM% -nologo -v:m >> "%LOG%" 2>&1
call :record "L0 C# build: Editor.Windows.Tests"
if "!RC!"=="0" set "WINDOWS_TEST_BUILD_OK=1"

rem VisualCapture.exe is what Tools\Test-Images.ps1 runs for the visual items. Test-Images.ps1 does not build, so it is built here.
>> "%LOG%" echo ===== L0 C# build: VisualCapture =====
dotnet build "%ROOT%\Tests\VisualCapture\VisualCapture.csproj" -c %CONFIG% %DOTNET_PLATFORM% -nologo -v:m >> "%LOG%" 2>&1
call :record "L0 C# build: VisualCapture"

rem ---- L0 MarkdownViewer (Rust, FR-DOC-11). cargo is required (D-DOC-133): no cargo is a FAIL. Warnings fail (D-ENG-44) ----
>> "%LOG%" echo ===== L0 MarkdownViewer =====
pushd "%ROOT%\Tools\MarkdownViewer"
where cargo >nul 2>&1
if errorlevel 1 (
    >> "%LOG%" echo cargo not found on PATH. Install Rust with rustup, see Tools\MarkdownViewer\README.md
    cmd /c exit 9009
) else (
    cargo build >> "%LOG%" 2>&1 && cargo clippy --all-targets -- -D warnings >> "%LOG%" 2>&1 && cargo fmt --check >> "%LOG%" 2>&1
)
call :record "L0 MarkdownViewer (cargo build, clippy -D warnings, fmt --check)"
popd
if "!RC!"=="0" set "MD_BUILD_OK=1"

rem ---- L0 scripts: the C++ under Samples\Demo\Assets\ (Time Of Day) goes to Samples\Demo\Library\ScriptAssemblies. Runtime.exe loads that DLL, and one folder serves Debug and Release, so it is rebuilt for this configuration before any test runs ----
>> "%LOG%" echo ===== L0 script build =====
pwsh -NoProfile -File "%ROOT%\Tools\Build-Scripts.ps1" -WorkTree "%ROOT%" -Configuration %CONFIG% >> "%LOG%" 2>&1
call :record "L0 script build (Assets to Library\ScriptAssemblies)"

rem ---- L1 unit tests (never run a stale exe: skip when the build failed) ----
if not "!CPP_BUILD_OK!"=="1" goto :skipcpp
>> "%LOG%" echo ===== L1 doctest =====
rem Tests that need Sponza (test suite RequiresSponza) run separately: Sponza is not in Git (Tools\GetSponza.ps1, D-TST-09).
rem doctest cannot SKIP at run time, so a missing Sponza is written as a SKIP line here, never as PASS (40_verification 3.5).
rem Split into ranges that run in parallel processes (Tests\Run-Doctest.ps1, D-PH-42). The exit code is the first failure.
pwsh -NoProfile -File "%ROOT%\Tests\Run-Doctest.ps1" -Exe "%BUILD%\tests\%CONFIG%\Runtime.Tests.exe" --test-suite-exclude=RequiresSponza,RequiresPix,RequiresHdrOutput,RequiresRaytracing --test-case-exclude="white furnace*,static camera*" >> "%LOG%" 2>&1
call :record "L1 C++ unit tests (doctest)"
rem White furnace test (FR-RND-01, D-PH-31 decision 5): its own line, so a FAIL stays visible without hiding the other L1 lines.
rem The CHECK and the tolerance (white_furnace in Tests\tolerances.json) are never changed to make it pass (development-rules 2.2).
>> "%LOG%" echo ===== L1 doctest: white furnace =====
"%BUILD%\tests\%CONFIG%\Runtime.Tests.exe" --test-case="white furnace*" >> "%LOG%" 2>&1
call :record "L1 furnace (white furnace test, FR-RND-01)"
rem TAA temporal stability (FR-RND-06 decision 3): its own line for the same reason. The tolerance is provisional
rem (taa_temporal_stability in Tests\tolerances.json); it is never changed to make it pass.
>> "%LOG%" echo ===== L1 doctest: taa-stability =====
"%BUILD%\tests\%CONFIG%\Runtime.Tests.exe" --test-case="static camera*" >> "%LOG%" 2>&1
call :record "L1 taa-stability (TAA static camera 60 frames, FR-RND-06)"
if exist "%ROOT%\Tests\Data\Sponza\glTF\Sponza.gltf" goto :sponzal1
>> "%OUT%" echo [SKIP] L1 Sponza import counts - missing data (run Tools\GetSponza.ps1)
set /a L1_SKIP+=1
goto :cppdone
:sponzal1
>> "%LOG%" echo ===== L1 doctest: RequiresSponza =====
"%BUILD%\tests\%CONFIG%\Runtime.Tests.exe" --test-suite=RequiresSponza >> "%LOG%" 2>&1
call :record "L1 Sponza import counts"
goto :cppdone
:skipcpp
>> "%OUT%" echo [SKIP] L1 C++ unit tests - C++ build failed
set "FAILED=1"
:cppdone

rem PIX capture test (FR-DBG-08, test suite RequiresPix): needs WinPixGpuCapturer.dll and Runtime.exe. PIX is optional (U-03-3).
rem doctest cannot SKIP at run time, so the test prints a PIX-SKIP line when the dll is not found: SKIP with a reason, never PASS.
rem Set SDENGINE_PIX_ROOT to an empty folder to check the SKIP path on a machine that has PIX.
if not "!CPP_BUILD_OK!"=="1" goto :pixdone
if not "!RUNTIME_BUILD_OK!"=="1" goto :pixdone
>> "%LOG%" echo ===== L1 doctest: RequiresPix =====
set "PIX_OUT=%BUILD%\pix-test-output.txt"
set "PIX_INFO="
"%BUILD%\tests\%CONFIG%\Runtime.Tests.exe" --test-suite=RequiresPix > "!PIX_OUT!" 2>&1
set "PIX_RC=!ERRORLEVEL!"
type "!PIX_OUT!" >> "%LOG%"
if not "!PIX_RC!"=="0" goto :pixfail
%SystemRoot%\System32\findstr.exe /b /c:"PIX-SKIP:" "!PIX_OUT!" >nul
if "!ERRORLEVEL!"=="0" goto :pixskip
for /f "delims=" %%l in ('%SystemRoot%\System32\findstr.exe /b /c:"PIX-CAPTURE:" "%BUILD%\pix-test-output.txt"') do set "PIX_INFO=%%l"
>> "%OUT%" echo [PASS] L1 PIX capture - wrote a non-empty .wpix within 10 seconds (!PIX_INFO!)
goto :pixdone
:pixskip
>> "%OUT%" echo [SKIP] L1 PIX capture - WinPixGpuCapturer.dll was not found (PIX is optional, U-03-3)
set /a L1_SKIP+=1
goto :pixdone
:pixfail
>> "%OUT%" echo [FAIL] L1 PIX capture - see %LOG%
set "FAILED=1"
:pixdone

rem HDR output color space test (FR-PP-07 acceptance 4, test suite RequiresHdrOutput): needs an HDR display.
rem doctest cannot SKIP at run time, so the test prints an HDR-SKIP line when no HDR display is attached: SKIP with a reason, never PASS.
if not "!CPP_BUILD_OK!"=="1" goto :hdrdone
>> "%LOG%" echo ===== L1 doctest: RequiresHdrOutput =====
set "HDR_OUT=%BUILD%\hdr-test-output.txt"
"%BUILD%\tests\%CONFIG%\Runtime.Tests.exe" --test-suite=RequiresHdrOutput > "!HDR_OUT!" 2>&1
set "HDR_RC=!ERRORLEVEL!"
type "!HDR_OUT!" >> "%LOG%"
if not "!HDR_RC!"=="0" goto :hdrfail
%SystemRoot%\System32\findstr.exe /b /c:"HDR-SKIP:" "!HDR_OUT!" >nul
if "!ERRORLEVEL!"=="0" goto :hdrskip
>> "%OUT%" echo [PASS] L1 HDR output color space - switched to HDR10 and scRGB on an HDR display
goto :hdrdone
:hdrskip
>> "%OUT%" echo [SKIP] L1 HDR output color space - no HDR display is attached
set /a L1_SKIP+=1
goto :hdrdone
:hdrfail
>> "%OUT%" echo [FAIL] L1 HDR output color space - see %LOG%
set "FAILED=1"
:hdrdone

rem Raytracing tests (NFR-01, test suite RequiresRaytracing, names start with [rt]): need Windows 11 and DXR Tier 1.1.
rem doctest cannot SKIP at run time, so the test prints an RT-SKIP line when the GPU lacks Tier 1.1: SKIP with a reason, never PASS.
rem When the environment section found a requirement not met, the tests run with SDENGINE_FORCE_NO_RAYTRACING=1 and print RT-SKIP too.
if not "!CPP_BUILD_OK!"=="1" goto :rtdone
>> "%LOG%" echo ===== L1 doctest: RequiresRaytracing =====
set "RT_OUT=%BUILD%\rt-test-output.txt"
set "RT_FORCE_SAVED=%SDENGINE_FORCE_NO_RAYTRACING%"
if defined RT_SKIP_REASON set "SDENGINE_FORCE_NO_RAYTRACING=1"
"%BUILD%\tests\%CONFIG%\Runtime.Tests.exe" --test-suite=RequiresRaytracing > "!RT_OUT!" 2>&1
set "RT_RC=!ERRORLEVEL!"
set "SDENGINE_FORCE_NO_RAYTRACING=!RT_FORCE_SAVED!"
type "!RT_OUT!" >> "%LOG%"
if not "!RT_RC!"=="0" goto :rtfail
%SystemRoot%\System32\findstr.exe /b /c:"RT-SKIP:" "!RT_OUT!" >nul
if "!ERRORLEVEL!"=="0" goto :rtskip
>> "%OUT%" echo [PASS] L1 raytracing tests (RequiresRaytracing) - DXR Tier 1.1 device, Debug Layer messages 0
goto :rtdone
:rtskip
if not defined RT_SKIP_REASON for /f "tokens=1,* delims=:" %%a in ('%SystemRoot%\System32\findstr.exe /b /c:"RT-SKIP:" "%BUILD%\rt-test-output.txt"') do set "RT_SKIP_REASON=%%b"
>> "%OUT%" echo [SKIP] L1 raytracing tests (RequiresRaytracing) - !RT_SKIP_REASON!
set /a L1_SKIP+=1
goto :rtdone
:rtfail
>> "%OUT%" echo [FAIL] L1 raytracing tests (RequiresRaytracing) - see %LOG%
set "FAILED=1"
:rtdone

rem License ledger check (NFR-08, D-AST-12). Does not depend on the build. [INFO] lines go to the result file.
>> "%LOG%" echo ===== L1 license ledger =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-Licenses.ps1" > "%BUILD%\license-check.txt" 2>&1
call :record "L1 license ledger (Samples/Demo/Assets/LICENSES.json)"
type "%BUILD%\license-check.txt" >> "%LOG%"
%SystemRoot%\System32\findstr.exe /b /l /c:"[INFO]" "%BUILD%\license-check.txt" >> "%OUT%"

rem Tests/Check-ThirdPartyNotices.ps1: every External\ folder, packages.config id and Directory.Packages.props id is in
rem Tools/ThirdPartyNotices.json, so that no shipped library is left out of ThirdPartyNotices.txt.
>> "%LOG%" echo ===== L1 third party notices =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-ThirdPartyNotices.ps1" -BinDir "%BUILD%\bin\%CONFIG%" > "%BUILD%\third-party-notices-check.txt" 2>&1
call :record "L1 third party notices (Check-ThirdPartyNotices.ps1)"
type "%BUILD%\third-party-notices-check.txt" >> "%LOG%"
%SystemRoot%\System32\findstr.exe /b /l /c:"[INFO]" "%BUILD%\third-party-notices-check.txt" >> "%OUT%"

rem No tracked file is left under Assets\ at the root. The demo project is in Samples\Demo.
>> "%LOG%" echo ===== L1 demo project =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-DemoProject.ps1" > "%BUILD%\demo-project.txt" 2>&1
call :record "L1 demo project (Check-DemoProject.ps1)"
type "%BUILD%\demo-project.txt" >> "%LOG%"

rem Asset files of the demo project (file names, .meta pairs).
>> "%LOG%" echo ===== L1 asset files =====
pwsh -NoProfile -File "%ROOT%\Tests\CheckAssets.ps1" > "%BUILD%\asset-files.txt" 2>&1
call :record "L1 asset files (CheckAssets.ps1)"
type "%BUILD%\asset-files.txt" >> "%LOG%"

rem Source size limits of the Runtime start-up code (NFR-12).
>> "%LOG%" echo ===== L1 source size =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-SourceSize.ps1" > "%BUILD%\source-size.txt" 2>&1
call :record "L1 source size (main.cpp, App/*.cpp)"
type "%BUILD%\source-size.txt" >> "%LOG%"

rem Float3 operations are defined only in Runtime/Core/Math (NFR-13).
>> "%LOG%" echo ===== L1 local math =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-LocalMath.ps1" > "%BUILD%\local-math.txt" 2>&1
call :record "L1 local math (Float3 operations)"
type "%BUILD%\local-math.txt" >> "%LOG%"

rem Runtime.exe and EditorLink do not include the Time Of Day headers.
>> "%LOG%" echo ===== L1 no time of day include =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-NoTimeOfDayInclude.ps1" > "%BUILD%\no-time-of-day-include.txt" 2>&1
call :record "L1 no time of day include (Runtime, EditorLink)"
type "%BUILD%\no-time-of-day-include.txt" >> "%LOG%"

rem Only the .cpp files of Runtime\Physics include the Jolt Physics headers.
>> "%LOG%" echo ===== L1 jolt include =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-JoltInclude.ps1" > "%BUILD%\jolt-include.txt" 2>&1
call :record "L1 jolt include (Runtime\Physics .cpp only)"
type "%BUILD%\jolt-include.txt" >> "%LOG%"

rem The types moved to scripts (Samples\Demo\Assets\Scripts) leave no file under Runtime\.
>> "%LOG%" echo ===== L1 moved scripts =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-MovedScripts.ps1" > "%BUILD%\moved-scripts.txt" 2>&1
call :record "L1 moved scripts (no TimeOfDay file under Runtime)"
type "%BUILD%\moved-scripts.txt" >> "%LOG%"

rem No removed test scene name is left, and every file under Tests\Scenes and Tests\Data is used.
>> "%LOG%" echo ===== L1 unused scenes =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-UnusedScenes.ps1" > "%BUILD%\unused-scenes.txt" 2>&1
call :record "L1 unused scenes (Check-UnusedScenes.ps1)"
type "%BUILD%\unused-scenes.txt" >> "%LOG%"

rem Runtime.exe and Runtime.Tests.exe use the engine DLL (FR-SCR-01).
>> "%LOG%" echo ===== L1 engine dll =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-EngineDll.ps1" -Configuration %CONFIG% -Platform %PLATFORM% > "%BUILD%\engine-dll.txt" 2>&1
call :record "L1 engine dll (dumpbin /dependents)"
type "%BUILD%\engine-dll.txt" >> "%LOG%"

rem Tools/Docs/Sync-PlanFolders.ps1 on a temporary work repo: moves, link fixes, commit contents.
>> "%LOG%" echo ===== L1 plan folder sync =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-SyncPlanFolders.ps1" > "%BUILD%\sync-plan-check.txt" 2>&1
call :record "L1 plan folder sync (Sync-PlanFolders.ps1)"
type "%BUILD%\sync-plan-check.txt" >> "%LOG%"

rem Tools/New-EditorPackage.ps1 on a temporary repo: folder and zip names, excluded files, non-ARM64 binaries fail.
>> "%LOG%" echo ===== L1 editor package =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-EditorPackage.ps1" > "%BUILD%\editor-package-check.txt" 2>&1
call :record "L1 editor package (New-EditorPackage.ps1)"
type "%BUILD%\editor-package-check.txt" >> "%LOG%"

rem Tests/Check-McpConfig.ps1: .mcp.json registers the sdengine MCP server, docs/MCP page is linked.
>> "%LOG%" echo ===== L1 mcp config =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-McpConfig.ps1" > "%BUILD%\mcp-config-check.txt" 2>&1
call :record "L1 mcp config (Check-McpConfig.ps1)"
type "%BUILD%\mcp-config-check.txt" >> "%LOG%"

rem Tests/Check-Hooks.ps1: block-git-push.sh allows pushes to non-main branches and blocks main, force, all, mirror.
>> "%LOG%" echo ===== L1 hooks =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-Hooks.ps1" > "%BUILD%\hooks-check.txt" 2>&1
call :record "L1 hooks (Check-Hooks.ps1)"
type "%BUILD%\hooks-check.txt" >> "%LOG%"

rem Tests/Check-FinishGroup.ps1: Finish-Group.ps1 pushes, merges by PR and fast-forwards main (temp repo, temp origin, fake gh).
>> "%LOG%" echo ===== L1 finish group =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-FinishGroup.ps1" > "%BUILD%\finish-group-check.txt" 2>&1
call :record "L1 finish group (Check-FinishGroup.ps1)"
type "%BUILD%\finish-group-check.txt" >> "%LOG%"

rem Tests/Check-UseWorktree.ps1: Use-Worktree.ps1 fetches origin and merges origin/main (temporary repo and bare origin).
>> "%LOG%" echo ===== L1 use worktree =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-UseWorktree.ps1" > "%BUILD%\use-worktree-check.txt" 2>&1
call :record "L1 use worktree (Check-UseWorktree.ps1)"
type "%BUILD%\use-worktree-check.txt" >> "%LOG%"

rem Tests/Check-OpsScripts.ps1: Invoke-RequirementOps.ps1 retries while index.lock is held, Watch-Worktrees.ps1 takes no
rem lock, Invoke-SecurityScan.ps1 keeps the branch name when the branch goes away (temp repos, fake scan, no network).
>> "%LOG%" echo ===== L1 ops scripts =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-OpsScripts.ps1" > "%BUILD%\ops-scripts-check.txt" 2>&1
call :record "L1 ops scripts (Check-OpsScripts.ps1)"
type "%BUILD%\ops-scripts-check.txt" >> "%LOG%"

rem Tests/Check-ScheduledSkip.ps1: the scheduled run fetches origin, skips an origin/main already tested,
rem and with -DryRun prints the origin/main commit to test before making the worktree (temp repo, bare origin).
>> "%LOG%" echo ===== L1 scheduled skip =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-ScheduledSkip.ps1" > "%BUILD%\scheduled-skip-check.txt" 2>&1
call :record "L1 scheduled skip (Check-ScheduledSkip.ps1)"
type "%BUILD%\scheduled-skip-check.txt" >> "%LOG%"
rem Tests/Check-ScheduledTests.ps1: the scheduled run puts the image candidates into main by push, pull request and
rem gh pr merge, in that order (checked with -DryRun on a temporary repository, a fake gh, no network).
>> "%LOG%" echo ===== L1 scheduled pr =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-ScheduledTests.ps1" > "%BUILD%\scheduled-tests-check.txt" 2>&1
call :record "L1 scheduled pr (Check-ScheduledTests.ps1)"
type "%BUILD%\scheduled-tests-check.txt" >> "%LOG%"
rem Tests/Check-ScheduledWorkflow.ps1: the scheduled workflow starts only by schedule and workflow_dispatch,
rem runs on the self-hosted GPU runner with contents: read, one concurrency group and a 360 minute timeout.
>> "%LOG%" echo ===== L1 scheduled workflow =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-ScheduledWorkflow.ps1" > "%BUILD%\scheduled-workflow-check.txt" 2>&1
call :record "L1 scheduled workflow (Check-ScheduledWorkflow.ps1)"
type "%BUILD%\scheduled-workflow-check.txt" >> "%LOG%"
rem Tests/Check-TestRunner.ps1: Install-TestRunner.ps1 -Check reports runner online, label sdengine-gpu,
rem fork PR approval all_external_contributors and no scheduled task (fake gh and schtasks, no network).
>> "%LOG%" echo ===== L1 test runner =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-TestRunner.ps1" > "%BUILD%\test-runner-check.txt" 2>&1
call :record "L1 test runner (Check-TestRunner.ps1)"
type "%BUILD%\test-runner-check.txt" >> "%LOG%"

rem Tools/AssetConvert/test_bvh_to_vrma.py: BVH to VRM Animation conversion, fit reference and key edits
rem (range, stretch, ping-pong, in place). Uses py -3 or python; a SKIP with the reason when neither is found.
set "PYCMD="
where py >nul 2>&1 && set "PYCMD=py -3"
if not defined PYCMD where python >nul 2>&1 && set "PYCMD=python"
if defined PYCMD goto :assetconvertrun
>> "%OUT%" echo [SKIP] L1 AssetConvert (bvh_to_vrma.py edits) - Python 3 not found (py or python)
set /a L1_SKIP+=1
goto :assetconvertdone
:assetconvertrun
>> "%LOG%" echo ===== L1 AssetConvert =====
%PYCMD% -B -I -X utf8 -m unittest discover -s "%ROOT%\Tools\AssetConvert" -p "test_bvh_to_vrma.py" > "%BUILD%\assetconvert-test.txt" 2>&1
call :record "L1 AssetConvert (bvh_to_vrma.py edits)"
type "%BUILD%\assetconvert-test.txt" >> "%LOG%"
:assetconvertdone

rem Runtime.exe checks at startup that it runs in UTF-8 mode (D-ENG-21) and stops otherwise.
rem It exits with 1 if the D3D12 Debug Layer reported any error or warning (NFR-02, D-ENG-51).
if not "!RUNTIME_BUILD_OK!"=="1" goto :skipruntime
>> "%LOG%" echo ===== L1 Runtime.exe startup =====
"%BUILD%\bin\%CONFIG%\Runtime.exe" --frames 3 --debug-layer --persistent-data-dir "%BUILD%\persistent-data" >> "%LOG%" 2>&1
call :record "L1 Runtime.exe draws 3 frames with no Debug Layer errors or warnings"
if exist "%BUILD%\persistent-data" rmdir /s /q "%BUILD%\persistent-data"
rem Demo v1 run through one day (FR-DEMO-01): no NaN/Inf, 0 < mean luminance < 1, flicker within tolerance, bones move.
>> "%LOG%" echo ===== L2 demo run =====
call :stamp
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene Assets/Scenes/demo_outdoor.scene --play --day-length 60 --fixed-delta 0.0333333 --frame-stats "%BUILD%\demo_frame_stats.csv" --debug-layer >> "%LOG%" 2>&1
set "DEMO_RC=!ERRORLEVEL!"
rem Largest change of mean luminance between neighboring frames (acceptance c) from the CSV, and the time taken.
set "DEMO_INFO="
for /f "usebackq delims=" %%s in (`powershell -NoProfile -Command "$r = @(Import-Csv '%BUILD%\demo_frame_stats.csv' -ErrorAction SilentlyContinue); $m = 0.0; for ($i = 1; $i -lt $r.Count; $i++) { $m = [Math]::Max($m, [Math]::Abs([double]$r[$i].mean_luminance - [double]$r[$i-1].mean_luminance)) }; 'max luminance delta {0:F4}, {1:F1} s' -f $m, ((Get-Date) - [datetime]::Parse('%START%')).TotalSeconds"`) do set "DEMO_INFO=%%s"
cmd /c exit !DEMO_RC!
call :record "L2 demo run (demo_outdoor.scene, one day, !DEMO_INFO!, frame stats in %BUILD%\demo_frame_stats.csv)"
>> "%LOG%" echo ===== L2 demo UI =====
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene Assets/Scenes/demo_ui.scene --resolution 1920x1080 --frames 10 --debug-layer >> "%LOG%" 2>&1
call :record "L2 demo UI (demo_ui.scene, 10 frames, no Debug Layer errors or warnings)"
>> "%LOG%" echo ===== L2 demo UI controls =====
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene Assets/Scenes/demo_ui_controls.scene --resolution 1920x1080 --frames 10 --debug-layer >> "%LOG%" 2>&1
call :record "L2 demo UI controls (demo_ui_controls.scene, 10 frames, no Debug Layer errors or warnings)"
>> "%LOG%" echo ===== L2 demo UI list =====
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene Assets/Scenes/demo_ui_list.scene --resolution 1920x1080 --frames 10 --debug-layer >> "%LOG%" 2>&1
call :record "L2 demo UI list (demo_ui_list.scene, 10 frames, no Debug Layer errors or warnings)"
>> "%LOG%" echo ===== L2 demo UI input =====
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene Assets/Scenes/demo_ui_input.scene --resolution 1920x1080 --frames 10 --debug-layer >> "%LOG%" 2>&1
call :record "L2 demo UI input (demo_ui_input.scene, 10 frames, no Debug Layer errors or warnings)"
>> "%LOG%" echo ===== L2 demo UI world =====
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene Assets/Scenes/demo_ui_world.scene --resolution 1920x1080 --frames 10 --debug-layer >> "%LOG%" 2>&1
call :record "L2 demo UI world (demo_ui_world.scene, 10 frames, no Debug Layer errors or warnings)"
rem Editor.Cli render in a temporary project: exit code 0 and a PNG of the requested size (FR-CLI-11). No golden.
rem A Debug Layer message makes the Debug Runtime.exe exit with non-zero, which fails render.
>> "%LOG%" echo ===== L2 Editor.Cli render =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-CliRender.ps1" -BinDir "%BUILD%\bin\%CONFIG%" >> "%LOG%" 2>&1
call :record "L2 Editor.Cli render writes a PNG of the requested size"
rem The physics sample scene passes validate and plays 300 frames without any warning, error or opened audio device.
>> "%LOG%" echo ===== L2 physics demo =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-DemoScene.ps1" -Scene Assets/Scenes/Physics.scene -Name Physics -BinDir "%BUILD%\bin\%CONFIG%" >> "%LOG%" 2>&1
call :record "L2 physics sample scene validates and plays 300 frames without warnings"
rem The Character Controller sample scene passes validate and plays 300 frames without any warning or error.
>> "%LOG%" echo ===== L2 character controller demo =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-DemoScene.ps1" -Scene Assets/Scenes/CharacterController.scene -Name CharacterController -BinDir "%BUILD%\bin\%CONFIG%" >> "%LOG%" 2>&1
call :record "L2 character controller sample scene validates and plays 300 frames without warnings"
rem The audio sample scene passes validate and plays 300 frames without any warning, error or opened audio device.
>> "%LOG%" echo ===== L2 audio demo =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-DemoScene.ps1" -Scene Assets/Scenes/Audio.scene -Name Audio -BinDir "%BUILD%\bin\%CONFIG%" >> "%LOG%" 2>&1
call :record "L2 audio sample scene validates and plays 300 frames without warnings"
rem The checkpoint sample scene passes validate and a restarted Runtime.exe continues from the saved position and count.
>> "%LOG%" echo ===== L2 checkpoint demo =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-CheckpointDemo.ps1" -BinDir "%BUILD%\bin\%CONFIG%" >> "%LOG%" 2>&1
call :record "L2 checkpoint sample scene continues from its save and survives a broken save"
rem Script DLLs built in a temporary project are loaded by a headless Runtime.exe from a per-process copy (FR-SCR-07).
>> "%LOG%" echo ===== L2 script load =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-ScriptLoad.ps1" -BinDir "%BUILD%\bin\%CONFIG%" >> "%LOG%" 2>&1
call :record "L2 script DLL is loaded by headless Runtime.exe and stays overwritable"
rem A test assembly (testAssembly in the asmdef) is built to Library\TestAssemblies and not loaded by a normal run.
>> "%LOG%" echo ===== L1 script tests =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-ScriptTests.ps1" -BinDir "%BUILD%\bin\%CONFIG%" >> "%LOG%" 2>&1
call :record "L1 script tests (Check-ScriptTests.ps1)"
rem A packaged game folder starts as a player and plays its first scene (FR-AID-09).
>> "%LOG%" echo ===== L1 player build =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-PlayerBuild.ps1" -BinDir "%BUILD%\bin\%CONFIG%" >> "%LOG%" 2>&1
call :record "L1 packaged Runtime.exe plays the first scene as a player"
rem The title and stage sample scenes pass validate and switch in order for 300 frames without any warning or error.
>> "%LOG%" echo ===== L2 demo scenes =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-DemoScenes.ps1" -BinDir "%BUILD%\bin\%CONFIG%" >> "%LOG%" 2>&1
call :record "L2 title and stage sample scenes switch in order without warnings"
goto :runtimedone
:skipruntime
>> "%OUT%" echo [SKIP] L1 Runtime.exe startup - Runtime.exe build failed
set "FAILED=1"
:runtimedone

if not "!CS_BUILD_OK!"=="1" goto :skipcs
>> "%LOG%" echo ===== L1 xUnit =====
if exist "%BUILD%\TestResults\editor-tests.trx" del "%BUILD%\TestResults\editor-tests.trx"
dotnet test "%ROOT%\Tests\Editor.Tests\Editor.Tests.csproj" -c %CONFIG% %DOTNET_PLATFORM% --no-build -nologo --logger "console;verbosity=normal" --logger "trx;LogFileName=editor-tests.trx" --results-directory "%BUILD%\TestResults" >> "%LOG%" 2>&1
set "CS_TEST_RC=!ERRORLEVEL!"
set "CS_SUMMARY=%BUILD%\TestResults\editor-tests-summary.txt"
if not exist "%BUILD%\TestResults" mkdir "%BUILD%\TestResults"
if exist "!CS_SUMMARY!" del "!CS_SUMMARY!"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tests\RunTests.TrxSummary.ps1" -TrxPath "%BUILD%\TestResults\editor-tests.trx" -TestExitCode !CS_TEST_RC! > "!CS_SUMMARY!" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
rem If the summary script could not run, it writes no result line. Record the failure here.
findstr /b /l /c:"[PASS] L1 C# unit tests" /c:"[FAIL] L1 C# unit tests" "!CS_SUMMARY!" > nul 2>&1
if "!ERRORLEVEL!"=="0" goto :cssummaryok
if exist "!CS_SUMMARY!" type "!CS_SUMMARY!" >> "%LOG%"
>> "%OUT%" echo [FAIL] L1 C# unit tests (xUnit) - summary script wrote no result, see %LOG%
set "FAILED=1"
goto :csdone
:cssummaryok
type "!CS_SUMMARY!" >> "%OUT%"
goto :csdone
:skipcs
>> "%OUT%" echo [SKIP] L1 C# unit tests - C# build failed
set "FAILED=1"
:csdone

if not "!WINDOWS_TEST_BUILD_OK!"=="1" goto :skipwindowstests
>> "%LOG%" echo ===== L1 Windows xUnit =====
dotnet test "%ROOT%\Tests\Editor.Windows.Tests\Editor.Windows.Tests.csproj" -c %CONFIG% %DOTNET_PLATFORM% --no-build -nologo --logger "console;verbosity=normal" >> "%LOG%" 2>&1
call :record "L1 Windows C# tests (xUnit)"
goto :windowstestsdone
:skipwindowstests
>> "%OUT%" echo [SKIP] L1 Windows C# tests - Editor.Windows.Tests build failed
set "FAILED=1"
:windowstestsdone

if not "!MD_BUILD_OK!"=="1" goto :skipmarkdowntests
>> "%LOG%" echo ===== L1 MarkdownViewer =====
pushd "%ROOT%\Tools\MarkdownViewer"
cargo test >> "%LOG%" 2>&1
call :record "L1 MarkdownViewer (cargo test)"
popd
goto :markdowntestsdone
:skipmarkdowntests
>> "%OUT%" echo [SKIP] L1 MarkdownViewer - L0 MarkdownViewer failed
set "FAILED=1"
:markdowntestsdone

rem ---- L2 UI automation (FlaUI starts the real Editor.exe, D-TST-09). Tests without an interactive desktop are SKIPped by the tests themselves ----
if /i "!UI_FILTER!"=="none" goto :skipuifilter
if not "!UI_BUILD_OK!"=="1" goto :skipui
>> "%LOG%" echo ===== L2 UI automation =====
if exist "%BUILD%\TestResults\editor-uitests.trx" del "%BUILD%\TestResults\editor-uitests.trx"
rem Measured values (for the final human check, FR-EDT-13): the tests append to measurements.txt, copied to the log below.
if exist "%BUILD%\TestResults\measurements.txt" del "%BUILD%\TestResults\measurements.txt"
set "UI_FILTER_ARG="
set "UI_LABEL=L2 UI automation (FlaUI)"
if not "!UI_FILTER!"=="" set UI_FILTER_ARG=--filter "!UI_FILTER!"
if not "!UI_FILTER!"=="" set "UI_LABEL=L2 UI automation (FlaUI, filter: !UI_FILTER!)"
dotnet test "%ROOT%\Tests\Editor.UiTests\Editor.UiTests.csproj" -c %CONFIG% %DOTNET_PLATFORM% --no-build !UI_FILTER_ARG! -nologo --logger "console;verbosity=normal" --logger "trx;LogFileName=editor-uitests.trx" --results-directory "%BUILD%\TestResults" >> "%LOG%" 2>&1
set "UI_TEST_RC=!ERRORLEVEL!"
if exist "%BUILD%\TestResults\measurements.txt" type "%BUILD%\TestResults\measurements.txt" >> "%LOG%"
set "UI_SUMMARY=%BUILD%\TestResults\editor-uitests-summary.txt"
if exist "!UI_SUMMARY!" del "!UI_SUMMARY!"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tests\RunTests.TrxSummary.ps1" -TrxPath "%BUILD%\TestResults\editor-uitests.trx" -TestExitCode !UI_TEST_RC! -Label "!UI_LABEL!" -AllowAllSkipped > "!UI_SUMMARY!" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
findstr /b /l /c:"[PASS] L2 UI automation" /c:"[FAIL] L2 UI automation" /c:"[SKIP] L2 UI automation" "!UI_SUMMARY!" > nul 2>&1
if "!ERRORLEVEL!"=="0" goto :uisummaryok
if exist "!UI_SUMMARY!" type "!UI_SUMMARY!" >> "%LOG%"
>> "%OUT%" echo [FAIL] L2 UI automation - summary script wrote no result, see %LOG%
set "FAILED=1"
goto :uidone
:uisummaryok
findstr /b /l /c:"[SKIP] L2 UI automation" "!UI_SUMMARY!" > nul 2>&1
if "!ERRORLEVEL!"=="0" set "UI_ALL_SKIPPED=1"
type "!UI_SUMMARY!" >> "%OUT%"
goto :uidone
:skipuifilter
>> "%OUT%" echo [SKIP] L2 UI automation - filter none (the scheduled tests run all, D-PH-33, D-PH-76)
set "UI_ALL_SKIPPED=1"
goto :uidone
:skipui
>> "%OUT%" echo [SKIP] L2 UI automation - Editor.UiTests build failed
set "FAILED=1"
:uidone
rem ---- L2 image tests ----
rem Runtime.exe draws headless and compares variants of one scene in one run, without a golden image (D-ENG-57):
rem exit 0 = PASS, 1 = FAIL, 3 = abort (FAIL), 5 = missing data (SKIP with a reason).
if /i "%IMAGE_MODE%"=="noimages" goto :skipimages
if not "!RUNTIME_BUILD_OK!"=="1" goto :skipl2
>> "%LOG%" echo ===== L2 image tests =====
rem Pass GPU timings (FR-DBG-03): test_sponza at 1080p, the first 120 frames dropped, the next 60 averaged. Not the reference GPU = SKIP with the values.
call :l2passtimings
rem Barrier variants (FR-RG-07): test_sponza at 1080p drawn with legacy and enhanced barriers in one run, compared without a golden image.
call :l2barriervariants
call :l2barrierframetime
rem Async compute (FR-RG-08): test_cornell_box_gi at 1080p with Tests/Scenes/gtao_and_scgi.volumeprofile laid under the scene volumes (GTAO and SCGI both drawn), with async compute off and on in one run. In the same scene, GTAO and the four SCGI passes must run on the compute queue.
call :l2asyncvariants
rem SCGI on async compute (FR-GI-07): the same comparison on test_cornell_box_gi at its own size with its own profile (SCGI on, no GTAO).
call :l2asyncvariantscornell
call :l2asyncqueues
rem SER trace (FR-GI-07-SER): test_sponza at 1080p drawn with the ray query trace and the SER trace in one run. SER not supported = SKIP.
call :l2servariants
rem test_sponza has no SCGI, so the same comparison on test_cornell_box_gi (SCGI on, data in Git) runs the SER trace.
call :l2servariantscornell
rem Upscalers (FR-RND-08): test_taa at 1080p, native vs Render Scale 0.6666667 in one run. FLIP mean and GPU frame time ratio. SDK not found = SKIP.
for %%m in (taau fsr dlss xess) do call :l2upscale %%m
>> "%OUT%" echo [INFO] SKIP: L1 !L1_SKIP!, L2 !L2_SKIP! (SKIP is not counted as PASS)
goto :l2done
:skipl2
>> "%OUT%" echo [SKIP] L2 image tests - Runtime.exe build failed
set "FAILED=1"
goto :l2done
:skipimages
>> "%OUT%" echo [SKIP] L2 image tests - noimages (the visual tests run in Tools\Test-Images.ps1, D-TST-40)
set "IMAGES_SKIPPED=1"
:l2done

>> "%OUT%" echo.
if not "!FAILED!"=="0" goto :resultfail
if "!IMAGES_SKIPPED!"=="1" goto :resultimagesskipped
if "!UI_ALL_SKIPPED!"=="1" goto :resultuiskipped
>> "%OUT%" echo RESULT: PASS - L0, L1, L2 UI automation and L2 image tests. SKIP is listed above.
goto :resultdone
:resultuiskipped
>> "%OUT%" echo RESULT: PASS - L0, L1 and L2 image tests. L2 UI automation skipped. SKIP is listed above.
goto :resultdone
:resultimagesskipped
>> "%OUT%" echo RESULT: PASS - L0 and L1. L2 image tests skipped (noimages). L2 UI automation: see above. SKIP is listed above.
goto :resultdone
:resultfail
>> "%OUT%" echo RESULT: FAIL - details: %LOG%
:resultdone
type "%OUT%"
popd
exit /b !FAILED!

:l2barriervariants
>> "%LOG%" echo ----- L2 barrier-variants -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_sponza --resolution 1920x1080 --compare-variants barrier-mode=legacy,enhanced --debug-layer --gpu-validation >> "%LOG%" 2>&1
set "BV_RC=%ERRORLEVEL%"
if "%BV_RC%"=="0" >> "%OUT%" echo [PASS] L2 barrier-variants - legacy and enhanced barriers give the same image within the image test tolerance, Debug Layer and GPU-Based Validation messages 0, enhanced barrier count not above legacy (FR-RG-07)
if "%BV_RC%"=="0" exit /b 0
if "%BV_RC%"=="5" >> "%OUT%" echo [SKIP] L2 barrier-variants - missing data or Enhanced Barriers not supported (exit code 5, see the log)
if "%BV_RC%"=="5" set /a L2_SKIP+=1
if "%BV_RC%"=="5" exit /b 0
>> "%OUT%" echo [FAIL] L2 barrier-variants - Runtime.exe exit code %BV_RC% (image difference, Debug Layer message or barrier count, see the log)
set "FAILED=1"
exit /b 0

:l2barrierframetime
set "BF_JSON=%BUILD%\perf\barrier.json"
if not exist "%BUILD%\perf" mkdir "%BUILD%\perf"
if exist "%BF_JSON%" del "%BF_JSON%"
>> "%LOG%" echo ----- L2 barrier-frame-time -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_sponza --resolution 1920x1080 --frames 720 --compare-variants barrier-mode=legacy,enhanced --debug-layer --gpu-validation --pass-timings "%BF_JSON%" >> "%LOG%" 2>&1
set "BF_RC=%ERRORLEVEL%"
set "BF_LINES=%BUILD%\perf\barrier_result.txt"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tools\Test-FrameTimeRatio.ps1" -JsonPath "%BF_JSON%" -RuntimeExitCode %BF_RC% > "%BF_LINES%" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
type "%BF_LINES%" >> "%OUT%"
type "%BF_LINES%" >> "%LOG%"
findstr /b /l /c:"[SKIP]" "%BF_LINES%" > nul 2>&1
if "!ERRORLEVEL!"=="0" set /a L2_SKIP+=1
exit /b 0

:l2asyncvariants
>> "%LOG%" echo ----- L2 async-variants -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_cornell_box_gi --volume-profile Tests/Scenes/gtao_and_scgi.volumeprofile --resolution 1920x1080 --compare-variants async-compute=off,on --debug-layer --gpu-validation >> "%LOG%" 2>&1
set "AV_RC=%ERRORLEVEL%"
if "%AV_RC%"=="0" >> "%OUT%" echo [PASS] L2 async-variants - async compute off and on give the same image on test_cornell_box_gi with GTAO and SCGI at 1080p within the image test tolerance, Debug Layer and GPU-Based Validation messages 0 (FR-RG-08)
if "%AV_RC%"=="0" exit /b 0
if "%AV_RC%"=="5" >> "%OUT%" echo [SKIP] L2 async-variants - missing data (exit code 5, see the log)
if "%AV_RC%"=="5" set /a L2_SKIP+=1
if "%AV_RC%"=="5" exit /b 0
>> "%OUT%" echo [FAIL] L2 async-variants - Runtime.exe exit code %AV_RC% (image difference or Debug Layer message, see the log)
set "FAILED=1"
exit /b 0

:l2asyncvariantscornell
>> "%LOG%" echo ----- L2 async-variants-cornell -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_cornell_box_gi --compare-variants async-compute=off,on --debug-layer --gpu-validation >> "%LOG%" 2>&1
set "AVC_RC=%ERRORLEVEL%"
if "%AVC_RC%"=="0" >> "%OUT%" echo [PASS] L2 async-variants-cornell - async compute off and on give the same image on test_cornell_box_gi (SCGI on) within the image test tolerance, Debug Layer and GPU-Based Validation messages 0 (FR-GI-07)
if "%AVC_RC%"=="0" exit /b 0
if "%AVC_RC%"=="5" >> "%OUT%" echo [SKIP] L2 async-variants-cornell - missing data (exit code 5, see the log)
if "%AVC_RC%"=="5" set /a L2_SKIP+=1
if "%AVC_RC%"=="5" exit /b 0
>> "%OUT%" echo [FAIL] L2 async-variants-cornell - Runtime.exe exit code %AVC_RC% (image difference or Debug Layer message, see the log)
set "FAILED=1"
exit /b 0

:l2servariants
>> "%LOG%" echo ----- L2 ser-variants -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_sponza --resolution 1920x1080 --compare-variants surface-cache-trace=ray-query,ser --debug-layer --gpu-validation >> "%LOG%" 2>&1
set "SV_RC=%ERRORLEVEL%"
if "%SV_RC%"=="0" >> "%OUT%" echo [PASS] L2 ser-variants - the ray query trace and the SER trace give the same image on test_sponza within the image test tolerance, Debug Layer and GPU-Based Validation messages 0 (FR-GI-07-SER)
if "%SV_RC%"=="0" exit /b 0
if "%SV_RC%"=="5" >> "%OUT%" echo [SKIP] L2 ser-variants - SER not supported or missing data (exit code 5, see the log)
if "%SV_RC%"=="5" set /a L2_SKIP+=1
if "%SV_RC%"=="5" exit /b 0
>> "%OUT%" echo [FAIL] L2 ser-variants - Runtime.exe exit code %SV_RC% (image difference or Debug Layer message, see the log)
set "FAILED=1"
exit /b 0

:l2servariantscornell
>> "%LOG%" echo ----- L2 ser-variants-cornell -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_cornell_box_gi --compare-variants surface-cache-trace=ray-query,ser --debug-layer --gpu-validation >> "%LOG%" 2>&1
set "SVC_RC=%ERRORLEVEL%"
if "%SVC_RC%"=="0" >> "%OUT%" echo [PASS] L2 ser-variants-cornell - the ray query trace and the SER trace give the same image on test_cornell_box_gi (SCGI on) within the image test tolerance, Debug Layer and GPU-Based Validation messages 0 (FR-GI-07-SER)
if "%SVC_RC%"=="0" exit /b 0
if "%SVC_RC%"=="5" >> "%OUT%" echo [SKIP] L2 ser-variants-cornell - SER not supported (exit code 5, see the log)
if "%SVC_RC%"=="5" set /a L2_SKIP+=1
if "%SVC_RC%"=="5" exit /b 0
>> "%OUT%" echo [FAIL] L2 ser-variants-cornell - Runtime.exe exit code %SVC_RC% (image difference or Debug Layer message, see the log)
set "FAILED=1"
exit /b 0

:l2asyncqueues
set "AQ_JSON=%BUILD%\perf\render_graph.json"
if not exist "%BUILD%\perf" mkdir "%BUILD%\perf"
if exist "%AQ_JSON%" del "%AQ_JSON%"
>> "%LOG%" echo ----- L2 async-queues -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_cornell_box_gi --volume-profile Tests/Scenes/gtao_and_scgi.volumeprofile --resolution 1920x1080 --async-compute on --dump-render-graph "%AQ_JSON%" --debug-layer >> "%LOG%" 2>&1
set "AQ_RC=%ERRORLEVEL%"
set "AQ_LINES=%BUILD%\perf\async_queues_result.txt"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tools\Test-RenderGraphQueues.ps1" -JsonPath "%AQ_JSON%" -RuntimeExitCode %AQ_RC% > "%AQ_LINES%" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
type "%AQ_LINES%" >> "%OUT%"
type "%AQ_LINES%" >> "%LOG%"
findstr /b /l /c:"[SKIP]" "%AQ_LINES%" > nul 2>&1
if "!ERRORLEVEL!"=="0" set /a L2_SKIP+=1
set "SD_LINES=%BUILD%\perf\scgi_declared_result.txt"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tools\Test-RenderGraphQueues.ps1" -JsonPath "%AQ_JSON%" -RuntimeExitCode %AQ_RC% -RequireDeclared SurfaceCacheAllocate,SurfaceCacheSchedule,SurfaceCacheTrace,SurfaceCacheEvict -DeclaredIfPresent BlasUpdate,SurfaceCacheSceneUpdate,SurfaceCacheGatherSamples,SurfaceCacheStatistics,SurfaceCacheResolve -Label "L2 scgi-declared" > "%SD_LINES%" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
type "%SD_LINES%" >> "%OUT%"
type "%SD_LINES%" >> "%LOG%"
findstr /b /l /c:"[SKIP]" "%SD_LINES%" > nul 2>&1
if "!ERRORLEVEL!"=="0" set /a L2_SKIP+=1
set "OD_LINES=%BUILD%\perf\overlap_declared_result.txt"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tools\Test-RenderGraphQueues.ps1" -JsonPath "%AQ_JSON%" -RuntimeExitCode %AQ_RC% -RequireDeclared "Shadow Map","Clustered Light Culling",Environment,"Exposure Prepare" -Label "L2 overlap-declared" > "%OD_LINES%" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
type "%OD_LINES%" >> "%OUT%"
type "%OD_LINES%" >> "%LOG%"
findstr /b /l /c:"[SKIP]" "%OD_LINES%" > nul 2>&1
if "!ERRORLEVEL!"=="0" set /a L2_SKIP+=1
set "AO_LINES=%BUILD%\perf\async_order_result.txt"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tools\Test-RenderGraphQueues.ps1" -JsonPath "%AQ_JSON%" -RuntimeExitCode %AQ_RC% -RequireGraphicsBetween "GTAO:GTAO Upsample","SurfaceCacheEvict:SurfaceCacheStatistics" -Label "L2 async-order" > "%AO_LINES%" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
type "%AO_LINES%" >> "%OUT%"
type "%AO_LINES%" >> "%LOG%"
findstr /b /l /c:"[SKIP]" "%AO_LINES%" > nul 2>&1
if "!ERRORLEVEL!"=="0" set /a L2_SKIP+=1
set "AD_JSON=%BUILD%\perf\async_default.json"
if exist "%AD_JSON%" del "%AD_JSON%"
>> "%LOG%" echo ----- L2 async-default-off -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_cornell_box_gi --volume-profile Tests/Scenes/gtao_and_scgi.volumeprofile --resolution 1920x1080 --dump-render-graph "%AD_JSON%" --debug-layer >> "%LOG%" 2>&1
set "AD_RC=%ERRORLEVEL%"
set "AD_LINES=%BUILD%\perf\async_default_result.txt"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tools\Test-RenderGraphQueues.ps1" -JsonPath "%AD_JSON%" -RuntimeExitCode %AD_RC% -RequireGraphicsOnly -Label "L2 async-default-off" > "%AD_LINES%" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
type "%AD_LINES%" >> "%OUT%"
type "%AD_LINES%" >> "%LOG%"
findstr /b /l /c:"[SKIP]" "%AD_LINES%" > nul 2>&1
if "!ERRORLEVEL!"=="0" set /a L2_SKIP+=1
exit /b 0

:l2upscale
>> "%LOG%" echo ----- L2 upscale-flip-%~1 -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_taa --resolution 1920x1080 --compare-variants render-scale=1,0.6666667 --upscaler %~1 --variant-tolerance upscaler_flip_mean --debug-layer --gpu-validation >> "%LOG%" 2>&1
set "UP_RC=%ERRORLEVEL%"
if "%UP_RC%"=="0" >> "%OUT%" echo [PASS] L2 upscale-flip-%~1 - FLIP mean of native and upscaled images within upscaler_flip_mean, Debug Layer and GPU-Based Validation messages 0 (FR-RND-08)
if "%UP_RC%"=="5" >> "%OUT%" echo [SKIP] L2 upscale-flip-%~1 - upscaler SDK or data not found (exit code 5, see the log)
if "%UP_RC%"=="5" set /a L2_SKIP+=1
if not "%UP_RC%"=="0" if not "%UP_RC%"=="5" >> "%OUT%" echo [FAIL] L2 upscale-flip-%~1 - Runtime.exe exit code %UP_RC% (FLIP mean or Debug Layer message, see the log)
if not "%UP_RC%"=="0" if not "%UP_RC%"=="5" set "FAILED=1"
rem The time run has no validation flags: GPU-Based Validation changes the GPU time. The flip run above checks the messages.
set "UP_JSON=%BUILD%\perf\upscale_%~1.json"
if not exist "%BUILD%\perf" mkdir "%BUILD%\perf"
if exist "%UP_JSON%" del "%UP_JSON%"
>> "%LOG%" echo ----- L2 upscale-time-%~1 -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_taa --resolution 1920x1080 --frames 720 --compare-variants render-scale=1,0.6666667 --upscaler %~1 --variant-tolerance upscaler_flip_mean --pass-timings "%UP_JSON%" >> "%LOG%" 2>&1
set "UP_RC=%ERRORLEVEL%"
set "UP_LINES=%BUILD%\perf\upscale_%~1_result.txt"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tools\Test-FrameTimeRatio.ps1" -JsonPath "%UP_JSON%" -Tolerance upscaler_frame_time_ratio -Label "L2 upscale-time-%~1" -RuntimeExitCode %UP_RC% > "%UP_LINES%" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
type "%UP_LINES%" >> "%OUT%"
type "%UP_LINES%" >> "%LOG%"
findstr /b /l /c:"[SKIP]" "%UP_LINES%" > nul 2>&1
if "!ERRORLEVEL!"=="0" set /a L2_SKIP+=1
exit /b 0

:l2passtimings
set "PT_JSON=%BUILD%\pass_timings.json"
if exist "%PT_JSON%" del "%PT_JSON%"
>> "%LOG%" echo ----- L2 pass GPU timings -----
"%BUILD%\bin\%CONFIG%\Runtime.exe" --scene test_sponza --resolution 1920x1080 --frames 180 --pass-timings "%PT_JSON%" --debug-layer >> "%LOG%" 2>&1
set "PT_RC=%ERRORLEVEL%"
set "PT_LINES=%BUILD%\pass_timings_result.txt"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tests\RunTests.PassTimings.ps1" -JsonPath "%PT_JSON%" -RuntimeExitCode %PT_RC% > "%PT_LINES%" 2>> "%LOG%"
if not "!ERRORLEVEL!"=="0" set "FAILED=1"
type "%PT_LINES%" >> "%OUT%"
type "%PT_LINES%" >> "%LOG%"
findstr /b /l /c:"[SKIP]" "%PT_LINES%" > nul 2>&1
if "!ERRORLEVEL!"=="0" set /a L2_SKIP+=1
exit /b 0
:novs
>> "%OUT%" echo [ERROR] Visual Studio C++ tools not found (vswhere)
type "%OUT%"
popd
exit /b 2

:stamp
set "START="
for /f "usebackq delims=" %%t in (`powershell -NoProfile -Command "(Get-Date).ToString('o')"`) do set "START=%%t"
exit /b 0

:record
set "RC=%ERRORLEVEL%"
set "ELAPSED="
if not "%~2"=="timed" goto :recordresult
if not defined START goto :recordresult
for /f "usebackq delims=" %%s in (`powershell -NoProfile -Command "'{0:N1} s' -f ((Get-Date) - [datetime]::Parse('%START%')).TotalSeconds"`) do set "ELAPSED= - build time %%s"
:recordresult
if "%RC%"=="0" goto :recordpass
>> "%OUT%" echo [FAIL] %~1 - exit code %RC%%ELAPSED%
set "FAILED=1"
exit /b 0
:recordpass
>> "%OUT%" echo [PASS] %~1%ELAPSED%
exit /b 0

# One entry point for the everyday commands. Run it from any PowerShell (Developer PowerShell is not required).
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   Tools\sd.ps1 help
#   Tools\sd.ps1 build   [Debug|Release] [-Quiet]   build the whole solution (C++ and C#)
#   Tools\sd.ps1 build   [Debug|Release] -Project <name>
#                                                   build only that project (name of a .vcxproj or .csproj, e.g. Core).
#                                                   Prints only error / warning C / warning LNK lines and one result line.
#                                                   -Quiet does the same for the whole solution.
#   Tools\sd.ps1 test    [Debug|Release]            Tests\RunTests.bat (build + unit tests)
#   Tools\sd.ps1 editor  [Debug|Release] [-NoBuild] build, then start Editor.exe
#   Tools\sd.ps1 runtime [Debug|Release]            run Runtime.exe that is already built
#   Add -Platform x64 to build, test or runtime for x64 (default ARM64). x64 output goes to Build\x64.
#   Tools\sd.ps1 docs                               update work/index.md, then check the docs
#   Tools\sd.ps1 protocol [Debug|Release]           build Runtime.exe, then rewrite protocol.json, schema.json and the generated C#
#                                                   under Editor/Editor.Core/Protocol/ (commit the result. D-EDT-20)
#   Tools\sd.ps1 scene <args...>                    run Build\bin\Debug\Editor.Cli.exe with the rest of the arguments
#                                                   (e.g. scene check Tests/Scenes/inspector_basic.scene). Does not build.
#                                                   Call it from PowerShell: pwsh -File reads --out as its own parameter.
#
# The details are in .claude/rules/build-and-test.md and .claude/rules/project-structure.md.
param(
    [Parameter(Position = 0)]
    [ValidateSet('help', 'build', 'test', 'editor', 'runtime', 'docs', 'protocol', 'scene')]
    [string]$Command = 'help',

    # Checked by hand below: for 'scene' this position is the first argument of Editor.Cli.
    [Parameter(Position = 1)]
    [string]$Configuration = 'Debug',

    [switch]$NoBuild,

    [string]$Project,

    [switch]$Quiet,

    # Build target. x64 output goes to Build\x64 (ARM64 stays in Build).
    [ValidateSet('ARM64', 'x64')]
    [string]$Platform = 'ARM64',

    # 'scene' passes these to Editor.Cli as they are.
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$Rest = @()
)

$ErrorActionPreference = 'Stop'
if ($Command -ne 'scene') {
    if ($Configuration -notin @('Debug', 'Release')) { throw "Unknown configuration '$Configuration' (Debug or Release)." }
    if ($Rest.Count -gt 0) { throw "Unknown arguments: $($Rest -join ' ')" }
}
$root = Split-Path -Parent $PSScriptRoot
$buildDir = if ($Platform -eq 'x64') { Join-Path $root 'Build\x64' } else { Join-Path $root 'Build' }
# x64 is cross-compiled with the ARM64-hosted tools.
$vcvarsName = if ($Platform -eq 'x64') { 'vcvarsarm64_amd64.bat' } else { 'vcvarsarm64.bat' }

function Find-MSBuild {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio was not found (vswhere.exe is missing).' }
    # Pick a Visual Studio that has both the C++ ARM64 tools and the .NET desktop workload.
    # (Same condition as RunTests.bat. Checking MSBuild alone can pick a Build Tools install without the workloads.)
    $found = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.ARM64 Microsoft.VisualStudio.Workload.ManagedDesktop -property installationPath | Select-Object -First 1
    if (-not $found) { throw 'MSBuild was not found (needs Visual Studio with the C++ tools and the .NET desktop workload).' }
    return $found
}

function Show-Help {
    Get-Content -LiteralPath $PSCommandPath | Where-Object { $_ -like '#*' } | ForEach-Object { $_.TrimStart('#').TrimStart() }
}

switch ($Command) {
    'help' {
        Show-Help
        exit 0
    }
    'build' {
        $vsPath = Find-MSBuild
        $vcvars = Join-Path $vsPath "VC\Auxiliary\Build\$vcvarsName"
        $target = Join-Path $root 'SDEngine.slnx'
        $restore = '-restore -p:RestorePackagesConfig=true'
        if ($Project) {
            $found = @(Get-ChildItem -LiteralPath $root -Recurse -Include "$Project.vcxproj", "$Project.csproj" -File |
                Where-Object { $_.FullName -notmatch '[\/](Build|External|packages|obj|bin)[\/]' })
            if ($found.Count -ne 1) { throw "Project '$Project' matched $($found.Count) files (need exactly 1)." }
            $target = $found[0].FullName
        }
        $cmd = "call `"$vcvars`" && msbuild `"$target`" $restore -p:Configuration=$Configuration -p:Platform=$Platform -m -v:m -nologo"
        if ($Project -or $Quiet) {
            $lines = & cmd /d /c $cmd 2>&1 | ForEach-Object { "$_" }
            $code = $LASTEXITCODE
            $lines | Where-Object { $_ -match 'error|warning C|warning LNK' } | Select-Object -Unique
            if ($code -eq 0) { Write-Host "BUILD OK ($Configuration, $Platform)" } else { Write-Host "BUILD FAILED ($Configuration, $Platform, exit $code)" }
            exit $code
        }
        & cmd /d /c $cmd
        exit $LASTEXITCODE
    }
    'test' {
        & cmd /c (Join-Path $root 'Tests\RunTests.bat') $Configuration '""' '""' $Platform
        exit $LASTEXITCODE
    }
    'editor' {
        $batArgs = @($Configuration)
        if ($NoBuild) { $batArgs += 'nobuild' }
        & cmd /c (Join-Path $root 'Tools\RunEditor.bat') @batArgs
        exit $LASTEXITCODE
    }
    'runtime' {
        $exe = Join-Path $buildDir "bin\$Configuration\Runtime.exe"
        if (-not (Test-Path $exe)) { throw "Not found: $exe  (run: Tools\sd.ps1 build $Configuration)" }
        Push-Location (Split-Path -Parent $exe)
        try { & $exe } finally { Pop-Location }
        exit $LASTEXITCODE
    }
    'docs' {
        & pwsh -NoProfile -File (Join-Path $root 'Tools\Docs\Update-DocsIndex.ps1')
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & pwsh -NoProfile -File (Join-Path $root 'Tools\Docs\Test-Docs.ps1')
        exit $LASTEXITCODE
    }
    'protocol' {
        # Build first, so that an old Runtime.exe never writes an old protocol.json / schema.json.
        $vsPath = Find-MSBuild
        $vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvarsarm64.bat'
        $project = Join-Path $root 'Runtime\Runtime\Runtime.vcxproj'
        & cmd /d /c "call `"$vcvars`" && msbuild `"$project`" -restore -p:RestorePackagesConfig=true -p:Configuration=$Configuration -p:Platform=ARM64 -m -v:m -nologo"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        $exe = Join-Path $root "Build\bin\$Configuration\Runtime.exe"
        $protocolDir = Join-Path $root 'Editor\Editor.Core\Protocol'
        & $exe --emit-protocol $protocolDir
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        $generator = Join-Path $root 'Tools\ProtocolGen\ProtocolGen.csproj'
        & dotnet run --project $generator -c $Configuration -- (Join-Path $protocolDir 'protocol.json') (Join-Path $protocolDir 'schema.json') (Join-Path $protocolDir 'Generated')
        exit $LASTEXITCODE
    }
    'scene' {
        $exe = Join-Path $buildDir 'bin\Debug\Editor.Cli.exe'
        if (-not (Test-Path $exe)) {
            Write-Host "Not found: $exe  (run: Tools\sd.ps1 build -Project Editor.Cli)"
            exit 1
        }
        $cliArgs = @($Rest)
        if ($PSBoundParameters.ContainsKey('Configuration')) { $cliArgs = @($Configuration) + $cliArgs }
        # PowerShell binds --project to this script's -Project, so give it back to Editor.Cli.
        if ($PSBoundParameters.ContainsKey('Project')) { $cliArgs += @('--project', $Project) }
        & $exe @cliArgs
        exit $LASTEXITCODE
    }
}

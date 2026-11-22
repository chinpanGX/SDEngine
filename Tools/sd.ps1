# One entry point for the everyday commands. Run it from any PowerShell (Developer PowerShell is not required).
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   Tools\sd.ps1 help
#   Tools\sd.ps1 build   [Debug|Release]            build the whole solution (C++ and C#)
#   Tools\sd.ps1 test    [Debug|Release]            Tests\RunTests.bat (build + unit tests)
#   Tools\sd.ps1 editor  [Debug|Release] [-NoBuild] build, then start Editor.exe
#   Tools\sd.ps1 runtime [Debug|Release]            run Runtime.exe that is already built
#   Tools\sd.ps1 docs                               update docs/index.md, then check the docs
#   Tools\sd.ps1 protocol [Debug|Release]           build Runtime.exe, then rewrite protocol.json, schema.json and the generated C#
#                                                   under Editor/Editor.Core/Protocol/ (commit the result. D-EDT-20)
#
# The details are in docs/rules/build-and-test.md and docs/project-structure.md.
param(
    [Parameter(Position = 0)]
    [ValidateSet('help', 'build', 'test', 'editor', 'runtime', 'docs', 'protocol')]
    [string]$Command = 'help',

    [Parameter(Position = 1)]
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',

    [switch]$NoBuild
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

function Find-MSBuild {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio was not found (vswhere.exe is missing).' }
    # C++ ツールと .NET デスクトップ開発の両方がある Visual Studio を選ぶ。
    # MSBuild だけを条件にすると、ワークロードの無い Build Tools が選ばれることがある（RunTests.bat と同じ条件）。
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
        $vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvarsarm64.bat'
        $solution = Join-Path $root 'SDEngine.slnx'
        & cmd /d /c "call `"$vcvars`" && msbuild `"$solution`" -restore -p:RestorePackagesConfig=true -p:Configuration=$Configuration -p:Platform=ARM64 -m -v:m -nologo"
        exit $LASTEXITCODE
    }
    'test' {
        & cmd /c (Join-Path $root 'Tests\RunTests.bat') $Configuration
        exit $LASTEXITCODE
    }
    'editor' {
        $batArgs = @($Configuration)
        if ($NoBuild) { $batArgs += 'nobuild' }
        & cmd /c (Join-Path $root 'Tools\RunEditor.bat') @batArgs
        exit $LASTEXITCODE
    }
    'runtime' {
        $exe = Join-Path $root "Build\bin\$Configuration\Runtime.exe"
        if (-not (Test-Path $exe)) { throw "Not found: $exe  (run: Tools\sd.ps1 build $Configuration)" }
        Push-Location (Split-Path -Parent $exe)
        try { & $exe } finally { Pop-Location }
        exit $LASTEXITCODE
    }
    'docs' {
        & pwsh -NoProfile -File (Join-Path $root 'docs\tools\Update-DocsIndex.ps1')
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & pwsh -NoProfile -File (Join-Path $root 'docs\tools\Test-Docs.ps1')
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
        & dotnet run --project $generator -c $Configuration -- (Join-Path $protocolDir 'protocol.json') (Join-Path $protocolDir 'Generated')
        exit $LASTEXITCODE
    }
}

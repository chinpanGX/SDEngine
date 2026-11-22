# Make compile_commands.json in the repository root, for clangd (clangd-lsp plugin, VS Code, etc.).
# ASCII only: Windows PowerShell 5.1 reads a UTF-8 file without BOM as the ANSI code page.
#
#   pwsh -NoProfile -File Tools\Gen-CompileCommands.ps1 [-Configuration Debug|Release]
#
# Reads every .vcxproj under Runtime/ and Tests/ (Platform=ARM64) with `msbuild -getItem:ClCompile`,
# and writes clang-cl style commands. The precompiled header is not used: pch.h is read with /FI.
# Run it again when a .vcxproj changes (a file is added, an include path or a define is changed).
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'Visual Studio was not found (vswhere.exe is missing).' }
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.ARM64 -property installationPath | Select-Object -First 1
if (-not $vsPath) { throw 'Visual Studio with the C++ ARM64 tools was not found.' }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvarsarm64.bat'

$projects = Get-ChildItem -LiteralPath (Join-Path $root 'Runtime'), (Join-Path $root 'Tests') -Recurse -Filter *.vcxproj
$entries = New-Object System.Collections.Generic.List[object]
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('sd-cc-' + [Guid]::NewGuid().ToString('N') + '.json')

try {
    foreach ($proj in $projects) {
        $cmd = "call `"$vcvars`" >nul 2>nul && msbuild `"$($proj.FullName)`" -nologo -p:Configuration=$Configuration -p:Platform=ARM64 -getItem:ClCompile -getProperty:IncludePath > `"$tmp`""
        & cmd /d /c $cmd
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $tmp) -or (Get-Item $tmp).Length -eq 0) { throw "msbuild -getItem failed: $($proj.FullName)" }
        $json = Get-Content -LiteralPath $tmp -Raw | ConvertFrom-Json

        # System headers (MSVC, Windows SDK) come from the IncludePath property.
        $sys = @($json.Properties.IncludePath -split ';' | Where-Object { $_ })
        foreach ($item in $json.Items.ClCompile) {
            $file = $item.FullPath
            if (-not $file -or $file -notmatch '\.(cpp|cc|cxx)$') { continue }
            $a = New-Object System.Collections.Generic.List[string]
            $a.Add('clang-cl'); $a.Add('--target=aarch64-pc-windows-msvc'); $a.Add('/std:c++latest')
            $a.Add('/EHsc'); $a.Add('/utf-8');
            foreach ($d in ($item.PreprocessorDefinitions -split ';' | Where-Object { $_ -and $_ -notlike '%(*' })) { $a.Add("-D$d") }
            foreach ($i in ($item.AdditionalIncludeDirectories -split ';' | Where-Object { $_ -and $_ -notlike '%(*' })) { $a.Add("/I$i") }
            foreach ($i in $sys) { $a.Add("/imsvc$i") }
            $forced = @($item.ForcedIncludeFiles -split ';' | Where-Object { $_ -and $_ -notlike '%(*' })
            if ($item.PrecompiledHeader -eq 'Use' -and $item.PrecompiledHeaderFile) {
                $pch = Join-Path $proj.DirectoryName $item.PrecompiledHeaderFile
                $forced += $(if (Test-Path $pch) { $pch } else { $item.PrecompiledHeaderFile })
            }
            foreach ($f in $forced) { $a.Add("/FI$f") }
            $a.Add('/c'); $a.Add($file)
            $entries.Add([ordered]@{ directory = $proj.DirectoryName; file = $file; arguments = @($a) })
        }
    }
}
finally { if (Test-Path $tmp) { Remove-Item -LiteralPath $tmp -Force } }

if ($entries.Count -eq 0) { throw 'No source files found. compile_commands.json was not written.' }
$out = Join-Path $root 'compile_commands.json'
$text = ConvertTo-Json -InputObject $entries.ToArray() -Depth 5
[IO.File]::WriteAllText($out, $text, (New-Object System.Text.UTF8Encoding($false)))
Write-Host "Wrote $out ($($entries.Count) files from $(@($projects).Count) projects)"

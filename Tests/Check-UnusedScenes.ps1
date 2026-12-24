# 消したテストシーンの名前と、使われないテスト用のファイルが残っていないことを確かめる。
# 条件 1: 消したシーンの名前が、Runtime/ Tests/ Tools/ Editor/ の中身とファイル名に無い。
# 条件 2: Tests/Scenes/ と Tests/Data/ に、どこからも参照されないファイルが無い。
# 見るのは Git が持つファイルだけ。生成物（Tests/Data/Generated/ など）は、消しても作り直せるので見ない。
# 実行: pwsh -NoProfile -File Tests/Check-UnusedScenes.ps1 [-Root <リポジトリの根>]
#   -Root が無いときは、自己検査のあとに、このリポジトリを調べる。
# 終了コード: 0 = 通った、1 = 見つかった、2 = git ls-files が失敗した。
param(
    [string]$Root
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.Encoding]::UTF8

$REMOVED_SCENES = @(
    'test_burley', 'test_debug_view', 'test_fxaa', 'test_game_view', 'test_rt_shadow', 'test_volume_gizmo',
    'test_pp_bloom', 'test_pp_channel_mixer', 'test_pp_chromatic_aberration', 'test_pp_color_curves',
    'test_pp_color_lookup', 'test_pp_depth_of_field_bokeh', 'test_pp_depth_of_field_gaussian', 'test_pp_exposure',
    'test_pp_film_grain', 'test_pp_lens_distortion', 'test_pp_lift_gamma_gain', 'test_pp_motion_blur',
    'test_pp_motion_blur_objects', 'test_pp_panini_projection', 'test_pp_screen_space_lens_flare',
    'test_pp_shadows_midtones_highlights', 'test_pp_split_toning', 'test_pp_vignette',
    'test_sky_2', 'test_sky_15', 'test_sky_60',
    'test_time_of_day_000', 'test_time_of_day_027', 'test_time_of_day_050', 'test_time_of_day_073',
    'test_toon_alpha',
    'test_toon_outline_none_near', 'test_toon_outline_none_far', 'test_toon_outline_world_near',
    'test_toon_outline_world_far', 'test_toon_outline_screen_near', 'test_toon_outline_screen_far'
)
# 名前を組み立てて書くコードも見つけるため、この始まりは、後ろに何が続いても一致とする。
$REMOVED_PREFIX = 'test_toon_outline_'
$NAME_FOLDERS = @('Runtime', 'Tests', 'Tools', 'Editor')

$TARGET_FOLDERS = @('Tests/Scenes/', 'Tests/Data/')
$REFERENCE_FOLDERS = @('Runtime/', 'Editor/', 'Tests/', 'Tools/', 'Samples/Demo/Assets/')
# .meta は入れない。同じ GUID を持つ .meta が 2 つあると、互いを参照していることになるため。
$REFERENCE_EXTENSIONS = @(
    '.h', '.cpp', '.hlsl', '.hlsli', '.cs', '.xaml', '.json', '.ps1', '.psm1', '.bat', '.py', '.csproj', '.vcxproj',
    '.props', '.targets', '.scene', '.prefab', '.mat', '.volumeprofile', '.renderpipeline', '.gltf', '.txt', '.md'
)
# 台帳はフォルダとファイルを並べるだけで、使っている証拠にならない。
$LEDGER = 'Samples/Demo/Assets/LICENSES.json'
# 名前を書かずにフォルダごと読むか、名前を組み立てて読むもの。参照が見つからなくても、使われている。
$EXCLUDED = @(
    'Tests/Scenes/visual/',                              # ビジュアルテストの項目。Tests/VisualCapture がフォルダごと読む
    'Tests/Data/Protocol/messages/',                     # 通信の見本。C# と C++ のテストがフォルダごと読む
    'Tests/Data/EditorPanels/Assets/Props/',             # エディタのパネルの画像テストが、プロジェクトのフォルダとして表示する
    'Tests/Data/KayKit/fbx/building_home_A_blue.fbx',    # FbxImporterTests.cpp が、名前と拡張子を組み立てて読む
    'Tests/Data/KayKit/gltf/building_home_A_blue.gltf'
)
$SELF = 'Tests/Check-UnusedScenes.ps1'
$WORD = 'A-Za-z0-9_'

function Test-UnderAny([string]$path, [string[]]$prefixes) {
    foreach ($prefix in $prefixes) {
        if ($path.StartsWith($prefix, [StringComparison]::Ordinal)) { return $true }
    }
    return $false
}

function Find-Problems([string]$root) {
    $tracked = @(git -C $root -c core.quotepath=false ls-files)
    if ($LASTEXITCODE -ne 0) {
        Write-Output "[FAIL] unused scenes: git ls-files failed in $root"
        return 2
    }
    $tracked = @($tracked | Where-Object { $_ -ne $SELF -and (Test-Path -LiteralPath (Join-Path $root $_) -PathType Leaf) })
    $errors = [Collections.Generic.List[string]]::new()

    # 条件 1。中身は git grep で探す。テキストかどうかの判定と行の番号を、git に任せる。
    $names = ($REMOVED_SCENES | ForEach-Object { [regex]::Escape($_) }) -join '|'
    $namePattern = "(^|[^$WORD])($REMOVED_PREFIX|($names)(`$|[^$WORD]))"
    $nameRegex = [regex]"(?<![$WORD])($REMOVED_PREFIX|($names)(?![$WORD]))"
    $existing = @($NAME_FOLDERS | Where-Object { Test-Path -LiteralPath (Join-Path $root $_) })
    if ($existing.Count -gt 0) {
        $hits = @(git -C $root -c core.quotepath=false grep -n -I -E -e $namePattern -- @existing ":(exclude)$SELF")
        foreach ($hit in $hits) {
            if ($hit -notmatch '^(.*?):(\d+):(.*)$') { continue }
            $path = $Matches[1]
            $line = $Matches[2]
            foreach ($match in $nameRegex.Matches($Matches[3])) {
                $errors.Add("[ERROR] removed scene name: $($match.Groups[1].Value): ${path}:$line")
            }
        }
    }
    foreach ($path in $tracked) {
        if (-not (Test-UnderAny $path ($NAME_FOLDERS | ForEach-Object { "$_/" }))) { continue }
        foreach ($match in $nameRegex.Matches($path)) {
            $errors.Add("[ERROR] removed scene name: $($match.Groups[1].Value): $path")
        }
    }

    # 条件 2。.meta は、本体が Git にあれば本体と一緒に見る。本体が無い .meta は、.meta を取った名前で見る。
    $trackedSet = [Collections.Generic.HashSet[string]]::new([string[]]$tracked)
    $targets = foreach ($path in $tracked) {
        if (-not (Test-UnderAny $path $TARGET_FOLDERS) -or (Test-UnderAny $path $EXCLUDED)) { continue }
        $isMeta = $path.EndsWith('.meta', [StringComparison]::Ordinal)
        $body = $isMeta ? $path.Substring(0, $path.Length - 5) : $path
        if ($isMeta -and $trackedSet.Contains($body)) { continue }
        $keys = @([IO.Path]::GetFileName($body))
        $meta = $isMeta ? $path : "$path.meta"
        if ($trackedSet.Contains($meta)) {
            $text = [IO.File]::ReadAllText((Join-Path $root $meta))
            if ($text -match '(?m)^guid:\s*([0-9a-fA-F]{32})') { $keys += $Matches[1] }
        }
        [pscustomobject]@{ Path = $path; Keys = $keys }
    }
    $targets = @($targets)
    if ($targets.Count -gt 0) {
        # 全部の名前と GUID を 1 つの正規表現にまとめ、参照する側のファイルを 1 回ずつ読む。
        # 長い名前を先に並べる。短い名前が、長い名前の始まりに一致して終わらないようにするため。
        $allKeys = @($targets.Keys | Sort-Object -Unique | Sort-Object Length -Descending | ForEach-Object { [regex]::Escape($_) })
        $keyRegex = [regex]::new("(?<![$WORD])(?=($($allKeys -join '|'))(?![$WORD]))", 'IgnoreCase')
        $referencedBy = [Collections.Generic.Dictionary[string, Collections.Generic.HashSet[string]]]::new([StringComparer]::OrdinalIgnoreCase)
        foreach ($path in $tracked) {
            if ($path -eq $LEDGER -or -not (Test-UnderAny $path $REFERENCE_FOLDERS)) { continue }
            if ($REFERENCE_EXTENSIONS -notcontains [IO.Path]::GetExtension($path)) { continue }
            foreach ($match in $keyRegex.Matches([IO.File]::ReadAllText((Join-Path $root $path)))) {
                $key = $match.Groups[1].Value
                if (-not $referencedBy.ContainsKey($key)) { $referencedBy[$key] = [Collections.Generic.HashSet[string]]::new() }
                [void]$referencedBy[$key].Add($path)
            }
        }
        foreach ($target in $targets) {
            $used = $false
            foreach ($key in $target.Keys) {
                # 自分の中に自分の名前があっても、使われている証拠にならない。
                if ($referencedBy.ContainsKey($key) -and @($referencedBy[$key] | Where-Object { $_ -ne $target.Path }).Count -gt 0) { $used = $true }
            }
            if (-not $used) { $errors.Add("[ERROR] unused: $($target.Path)") }
        }
    }

    $errors | ForEach-Object { Write-Output $_ }
    if ($errors.Count -gt 0) {
        Write-Output "[FAIL] unused scenes: $($errors.Count) problems"
        return 1
    }
    Write-Output "[OK] unused scenes: no removed scene name, no unused file under $($TARGET_FOLDERS -join ', ')"
    return 0
}

function Invoke-SelfTest {
    $temp = Join-Path ([IO.Path]::GetTempPath()) "sd-unused-scenes-$PID"
    Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction Ignore
    $guid = '0123456789abcdef0123456789abcdef'
    $duplicate = 'fedcba9876543210fedcba9876543210'
    # 期待する [ERROR] のもとになる見本。2 回目は、これらを消して 0 件になることを確かめる。
    $bad = [ordered]@{
        'Tests/Scenes/unused.scene'                 = '{}'
        'Tests/Data/dup_a.volumeprofile'            = '{}'
        'Tests/Data/dup_a.volumeprofile.meta'       = "guid: $duplicate"
        'Tests/Data/dup_b.volumeprofile'            = '{}'
        'Tests/Data/dup_b.volumeprofile.meta'       = "guid: $duplicate"
        'Tools/a.ps1'                               = "`$x = 1`n# test_burley を描く"
        'Tools/b.ps1'                               = '$name = "test_toon_outline_$($mode)"'
        'Tests/Scenes/test_sky_2.scene'             = '{}'
    }
    $good = [ordered]@{
        'Runtime/Runtime/TestScenes.cpp'            = 'Load("used.scene");'
        'Tests/Scenes/used.scene'                   = "{ `"profile`": `"$guid`" }"
        'Samples/Demo/Assets/LICENSES.json'                      = '{ "files": ["unused.scene"] }'
        'Samples/Demo/Assets/Scenes/sky.scene'                   = '{ "from": "test_sky_2.scene" }'
        'Tests/Data/by_guid.volumeprofile'          = '{}'
        'Tests/Data/by_guid.volumeprofile.meta'     = "guid: $guid"
        'Tests/Data/Protocol/messages/Ack.json'     = '{}'
        'Tools/c.ps1'                               = '$name = "test_pp_exposure_histogram"'
    }
    $expected = @(
        '[ERROR] removed scene name: test_burley: Tools/a.ps1:2',
        '[ERROR] removed scene name: test_sky_2: Tests/Scenes/test_sky_2.scene',
        '[ERROR] removed scene name: test_toon_outline_: Tools/b.ps1:1',
        '[ERROR] unused: Tests/Data/dup_a.volumeprofile',
        '[ERROR] unused: Tests/Data/dup_b.volumeprofile',
        '[ERROR] unused: Tests/Scenes/unused.scene'
    )
    try {
        foreach ($entry in @($bad.GetEnumerator()) + @($good.GetEnumerator())) {
            $file = Join-Path $temp $entry.Key
            [void](New-Item -ItemType Directory -Force (Split-Path -Parent $file))
            [IO.File]::WriteAllText($file, $entry.Value)
        }
        git -C $temp init -q
        git -C $temp -c core.autocrlf=false add -A
        # Git に入れないファイルは、参照が無くても出ない。
        $generated = Join-Path $temp 'Tests/Data/Generated/old.vrm'
        [void](New-Item -ItemType Directory -Force (Split-Path -Parent $generated))
        [IO.File]::WriteAllText($generated, 'x')

        $output = @(pwsh -NoProfile -File $PSCommandPath -Root $temp)
        $code = $LASTEXITCODE
        $found = @($output | Where-Object { $_ -like '`[ERROR`]*' } | Sort-Object)
        if ($code -ne 1 -or (Compare-Object $expected $found)) {
            Write-Output "[FAIL] unused scenes self-test: exit code $code, expected 1 and these lines:"
            $expected | ForEach-Object { Write-Output "  expected: $_" }
            $found | ForEach-Object { Write-Output "  found:    $_" }
            return $false
        }
        foreach ($key in $bad.Keys) { Remove-Item -LiteralPath (Join-Path $temp $key) }
        # -A にすると、Git に入れない見本まで足してしまう。
        git -C $temp add -u
        $output = @(pwsh -NoProfile -File $PSCommandPath -Root $temp)
        $code = $LASTEXITCODE
        $found = @($output | Where-Object { $_ -like '`[ERROR`]*' })
        if ($code -ne 0 -or $found.Count -ne 0) {
            Write-Output "[FAIL] unused scenes self-test: exit code $code after the bad samples were removed, expected 0 and no [ERROR]"
            $found | ForEach-Object { Write-Output "  found:    $_" }
            return $false
        }
        Write-Output '[OK] unused scenes self-test'
        return $true
    }
    finally {
        Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction Ignore
    }
}

if (-not $Root) {
    $selfTest = @(Invoke-SelfTest)
    $selfTest | Where-Object { $_ -is [string] } | ForEach-Object { Write-Output $_ }
    if ($selfTest[-1] -ne $true) { exit 1 }
    $Root = Split-Path -Parent $PSScriptRoot
}
$result = @(Find-Problems $Root)
$result | Where-Object { $_ -is [string] } | ForEach-Object { Write-Output $_ }
exit $result[-1]

# 配布物に入っている外部のライブラリの名前、版、ライセンスの原文を、1 つのファイルにまとめる。
# 対象の一覧は Tools/ThirdPartyNotices.json。原文は、submodule、NuGet のパッケージ、リポジトリの中のファイルから写す。
# 文を手で写すと、版を上げたときに古い文が残るため、このスクリプトは文を持たない。
#   - Game: Runtime.exe と SDEngine.dll に入るものと、同梱する素材。書き出したゲームに入れる
#   - Editor: Game の全部と、エディタの C# の NuGet。C# の分は、出力の *.deps.json から取る。間接の依存の dll も配るため
# 実行: pwsh -NoProfile -File Tools/New-ThirdPartyNotices.ps1 -Out <ファイル> [-Target Game|Editor] [-Bin <出力のフォルダ>] [-Root <リポジトリ>]
#   -Bin: Editor のときに *.deps.json を探すフォルダ。Editor では必ず渡す。読めないか、パッケージが 1 つも無ければ失敗する
# 原文がパッケージに無いものは、公開元から取って Tools/ThirdPartyLicenses/ に置いたファイル（一覧の repoFiles）を使う。
# それも無いものは、理由（noTextReason）が一覧にあるときだけ、名前と URL を書いて「原文なし: <名前>」を出す。無ければ失敗する。
# 終了コード: 0 = 作った、1 = 作れなかった（一覧のファイルや目印が無い、一覧と出力が食い違う）
param(
    [Parameter(Mandatory)][string]$Out,
    [ValidateSet('Game', 'Editor')][string]$Target = 'Game',
    [string]$Bin,
    [string]$Root = (Split-Path -Parent $PSScriptRoot)
)
$ErrorActionPreference = 'Stop'
$LICENSE_FILE_PATTERN = '^(LICEN[SC]E|COPYING|NOTICE|ThirdPartyNotices|THIRD-PARTY-NOTICES)'
$wanted = $Target -eq 'Editor' ? @('game', 'editor') : @('game')
$list = Get-Content -LiteralPath (Join-Path $Root 'Tools/ThirdPartyNotices.json') -Raw | ConvertFrom-Json
$body = [System.Text.StringBuilder]::new()
$names = [System.Collections.Generic.List[string]]::new()
$noText = [System.Collections.Generic.List[string]]::new()
# 同じ文（AvalonDock の 6 つのパッケージなど）を何度も載せない
$seen = @{}

function Read-Text([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "ライセンスのファイルが無い: $Path" }
    ([System.IO.File]::ReadAllText($Path) -replace "`r`n?", "`n").Trim("`n", ' ', [char]0xFEFF)
}

# ソースの中にだけある文を、目印の行から目印の行まで切り出す
function Read-Part([string]$Path, [string]$From, [string]$To) {
    $lines = (Read-Text $Path) -split "`n"
    $start = -1; $end = -1
    for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($start -lt 0) { if ($lines[$i] -match $From) { $start = $i } else { continue } }
        if ($lines[$i] -match $To) { $end = $i; break }
    }
    if ($end -lt 0) { throw "ライセンスの目印が見つからない: $Path（$From から $To）" }
    $lines[$start..$end] -join "`n"
}

function Add-Text([string]$Owner, [string]$Label, [string]$Text) {
    if ([string]::IsNullOrWhiteSpace($Text)) { throw "ライセンスの文が空: $Owner の $Label" }
    $null = $body.Append("`n[$Label]`n")
    if ($seen.ContainsKey($Text)) { $null = $body.Append("Same text as $($seen[$Text]) above.`n"); return }
    $seen[$Text] = "[$Label] of $Owner"
    $null = $body.Append($Text).Append("`n")
}

function Add-Header([string]$Name, [string]$Version, [string]$Url) {
    $title = ("$Name $Version").Trim()
    $names.Add($title)
    $null = $body.Append("`n" + ('=' * 80) + "`n$title`n$Url`n" + ('-' * 80) + "`n")
}

# 一覧の 1 件（か、その中の部品）の文を書く。files は Base から、repoFiles はリポジトリの根からの相対パス。書いた数を返す
function Add-Texts($Item, [string]$Owner, [string]$Base, [string]$Prefix) {
    $count = 0
    foreach ($file in @($Item.files | Where-Object { $_ })) { Add-Text $Owner "$Prefix$(Split-Path -Leaf $file)" (Read-Text (Join-Path $Base $file)); $count++ }
    if ($Item.file) { Add-Text $Owner "$Prefix$($Item.file)" (Read-Part (Join-Path $Base $Item.file) $Item.from $Item.to); $count++ }
    # パッケージに原文が無いものは、公開元から取ってリポジトリに置いたファイルを使う。取った場所を、まとめにも残す
    foreach ($file in @($Item.repoFiles | Where-Object { $_ })) { Add-Text $Owner "$Prefix$($file.source)" (Read-Text (Join-Path $Root $file.path)); $count++ }
    $count
}

# 原文の無いまま配らないよう、理由を一覧に書いたものだけを、名前と URL だけで通す
function Add-NoText([string]$Owner, $Item, [string]$License, [string]$Url, [string]$Copyright) {
    if (-not $Item.noTextReason) { throw "ライセンスの原文が無い: $Owner（一覧に files、repoFiles か、理由 noTextReason を書く）" }
    $noText.Add($Owner)
    if ($License) { $null = $body.Append("`nLicense: $License`n") }
    if ($Copyright) { $null = $body.Append("Copyright: $Copyright`n") }
    $null = $body.Append("The license text is not included: $($Item.noTextReason) See $Url`n")
}

function Add-Entry($Entry, [string]$Version, [string]$Base) {
    Add-Header $Entry.name $Version $Entry.url
    if ((Add-Texts $Entry $Entry.name $Base '') -eq 0) { Add-NoText $Entry.name $Entry $Entry.license $Entry.url $Entry.copyright }
    foreach ($part in @($Entry.parts | Where-Object { $_ })) {
        $owner = "$($part.name) (included in $($Entry.name))"
        if ((Add-Texts $part $owner $Base "$($part.name): ") -eq 0) { $null = $body.Append("`n[$($part.name)]"); Add-NoText $owner $part $part.license $part.url $null }
    }
}

try {
    foreach ($e in $list.submodules | Where-Object { $_.in -in $wanted }) {
        Add-Entry $e "$($e.version) (commit $($e.commit.Substring(0, 7)))" (Join-Path $Root $e.folder)
    }

    [xml]$config = Get-Content -LiteralPath (Join-Path $Root 'Runtime/Runtime/packages.config') -Raw
    foreach ($e in $list.cppPackages | Where-Object { $_.in -in $wanted }) {
        $version = ($config.packages.package | Where-Object id -eq $e.id).version
        if (-not $version) { throw "packages.config に無い: $($e.id)" }
        Add-Entry $e $version (Join-Path $Root "packages/$($e.id).$version")
    }

    foreach ($e in $list.assets | Where-Object { $_.in -in $wanted }) { Add-Entry $e "$($e.version)" $Root }

    if ($Target -eq 'Editor') {
        # C# の分が抜けたまとめを、黙って作らない
        if (-not $Bin) { throw 'Editor では、*.deps.json のある出力のフォルダを -Bin で渡す' }
        # 配る dll を持つパッケージだけを取る。ProtocolGen は一式に入れないので見ない
        $packages = @{}
        foreach ($deps in Get-ChildItem -LiteralPath $Bin -Filter '*.deps.json' | Where-Object Name -notmatch '^ProtocolGen\.') {
            try { $json = Get-Content -LiteralPath $deps.FullName -Raw | ConvertFrom-Json -AsHashtable }
            catch { throw "JSON として読めない: $($deps.FullName)" }
            foreach ($assets in $json.targets.Values) {
                foreach ($key in $assets.Keys) {
                    $a = $assets[$key]
                    if ($json.libraries[$key].type -eq 'package' -and ($a.runtime.Count -or $a.native.Count -or $a.resources.Count)) { $packages[$key] = $true }
                }
            }
        }
        if ($packages.Count -eq 0) { throw "$Bin の *.deps.json に、C# の NuGet のパッケージが 1 つも無い" }
        $ids = @($packages.Keys | ForEach-Object { ($_ -split '/')[0] })
        foreach ($e in $list.csPackages) {
            if ($e.in -eq 'editor' -and $e.id -notin $ids) { throw "一覧では配るとしている $($e.id) が、$Bin の *.deps.json に無い" }
            if ($e.in -eq 'none' -and $e.id -in $ids) { throw "一覧では配らないとしている $($e.id) が、$Bin の *.deps.json にある" }
        }
        $cache = $env:NUGET_PACKAGES ? $env:NUGET_PACKAGES : (Join-Path $HOME '.nuget/packages')
        foreach ($key in $packages.Keys | Sort-Object) {
            $id, $version = $key -split '/'
            $dir = Join-Path $cache "$($id.ToLowerInvariant())/$version"
            $nuspecFile = Join-Path $dir "$($id.ToLowerInvariant()).nuspec"
            if (-not (Test-Path -LiteralPath $nuspecFile)) { throw "NuGet のパッケージが無い: $dir" }
            $meta = ([xml](Get-Content -LiteralPath $nuspecFile -Raw)).package.metadata
            $url = $meta.repository.url ? $meta.repository.url : $meta.projectUrl
            Add-Header $id $version $url
            $files = @(Get-ChildItem -LiteralPath $dir -File | Where-Object Name -match $LICENSE_FILE_PATTERN | Sort-Object Name)
            # 文があるのは依存の分（THIRD-PARTY-NOTICES）だけで、パッケージ自身の文が無いことがある
            if (-not ($files | Where-Object Name -match '^(LICEN[SC]E|COPYING)')) {
                $extra = $list.csLicenses | Where-Object { $id -in $_.ids } | Select-Object -First 1
                # 古い版の文を載せないよう、版を上げたら取り直させる
                if ($extra -and $extra.version -ne $version) { throw "$id の版（$version）が、一覧の csLicenses（$($extra.version)）と違う。ライセンスを取り直す" }
                if ((Add-Texts $extra $id $Root '') -eq 0) { Add-NoText $id $extra $meta.license.'#text' $url $meta.copyright }
            }
            foreach ($f in $files) { Add-Text $id $f.Name (Read-Text $f.FullName) }
        }
    }
}
catch {
    Write-Output "FAIL: $($_.Exception.Message)"
    exit 1
}

$what = $Target -eq 'Editor' ? 'the SDEngine editor and runtime' : 'the SDEngine runtime, which this game is built on'
$head = "THIRD-PARTY NOTICES`n`nThis file lists the third-party components included in $what.`n" +
    "Each entry has the name, the version and the license text copied from the component's own distribution.`n`n" +
    "Components:`n" + (($names | ForEach-Object { "  - $_" }) -join "`n") + "`n"
$null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent ([System.IO.Path]::GetFullPath($Out)))
[System.IO.File]::WriteAllText([System.IO.Path]::GetFullPath($Out), $head + $body.ToString())
$noText | ForEach-Object { Write-Output "原文なし: $_" }
Write-Output "OK: $Out（$($names.Count) 件）"
exit 0

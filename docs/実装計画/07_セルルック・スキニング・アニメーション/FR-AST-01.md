# FR-AST-01 資材の同梱

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [43_資材](../../仕様書/キャラクター/43_資材.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[43_資材](../../仕様書/キャラクター/43_資材.md) §2、§3.1、§3.4）、D-AST-01、D-AST-05〜07、D-AST-09、D-AST-10、U-15、[batch-files](../../rules/batch-files.md)、[build-and-test](../../rules/build-and-test.md)、[files-and-git](../../rules/files-and-git.md) から作った。`RunTests.bat` の行の書き方は、今の `Tests/RunTests.bat` の `:record` に合わせた。

### 受け入れ条件（仕様書のまま）

§3.1 の表のファイルが、その場所にある（ファイルの有無で判定する）。`Tests/` に置く検査スクリプトで、`RunTests.bat` の L1 で判定する（FR-AST-02 と同じスクリプト。§3.4）。アイドルは、作って置いたら §3.1 の表に場所を書き、検査の対象にする（D-AST-09）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| テスト | `Tests/CheckAssets.ps1` | `-RepoRoot <パス>`（既定はスクリプトの 1 つ上） | PowerShell の検査スクリプト。§3.1 の表から写した一覧（下の表）のファイルとフォルダが、その場所にあるかを調べる。無いものを 1 行ずつ名前で出し、1 つでもあれば終了コード 1、全部あれば 0。資材のライセンスとクレジットの明記（FR-AST-02）の検査も、あとで同じスクリプトに足す |
| テスト | `Tests/RunTests.bat`（足す） | L1 の行「L1 asset files and licenses (43_assets 3.1, 3.4)」 | `powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\Tests\CheckAssets.ps1"` を実行し、出力を `Build/test-log.txt` に足し、`call :record` で結果を `Build/test-results.txt` に 1 行書く。ビルドに依らないので、C++ と C# のビルドが失敗しても回す。`.bat` は ASCII だけで書く（[batch-files](../../rules/batch-files.md)） |
| 資材 | `Assets/Motions/Idle/` のアイドル | — | ChatVRM の `idle_loop.vrma` と、LICENSE.txt（MIT）、NOTICE.md。2026-11-23 に置いた（D-AST-13。impl/03c 6643a5b）。この要件では作らず、検査の一覧に入れるだけ |

検査の一覧（§3.1 の表の「場所」と「一緒に置いたもの」の列から写す。表が変わったら、スクリプトも同じ変更で直す）:

| 資材 | 調べるもの |
|---|---|
| キャラクター | `Assets/Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm`、同じフォルダの `LICENSE.md` |
| 背景（Forest Nature Pack） | `Assets/Environment/KayKit/Forest/` があり、`.gltf` が 1 つ以上ある（ファイルだけを数える）。各 `.gltf` が参照する外部のバッファ（`.bin`）とテクスチャ（`data:` は除く）が、`.gltf` の隣にある |
| 背景（City Builder Bits） | `Assets/Environment/KayKit/CityBuilderBits/` があり、`.gltf` が 1 つ以上ある（ファイルだけを数える）。各 `.gltf` が参照する外部のバッファ（`.bin`）とテクスチャ（`data:` は除く）が、`.gltf` の隣にある |
| 歩行 | `Assets/Motions/Walk/walk_normal_002.vrma`、同じフォルダの `LICENSE.txt`、`NOTICE.md` |
| 歩行の変換のスクリプトと元の BVH | `Tools/AssetConvert/README.md`、`bvh_to_vrma.py`、`bvhlib.py`、`tpose_fit.py`（同じフォルダ）、`Tools/AssetConvert/source/dataset-1_walk_normal_002.bvh`、`Tools/AssetConvert/source/` の LICENSE で始まるファイル |
| アイドル | `Assets/Motions/Idle/idle_loop.vrma`、`Assets/Motions/Idle/LICENSE.txt`、`Assets/Motions/Idle/NOTICE.md`（D-AST-13） |

- 今ある資材（キャラクター、KayKit の 2 パック、歩行）は、§3.1 の場所に置かれている（2026-11-22 に `Assets/` を見て確かめた）。
- ライセンスの文の中身（LICENSE で始まるファイル、NOTICE.md、README.md の表）の検査は、FR-AST-02 で足す。この要件では、§3.1 の表に名前で書かれたファイルがあることだけを見る。

アイドルの用意（済み。2026-11-23 に、データセットに適した区間が無かったため、4 の ChatVRM の `idle_loop.vrma` を置いた。D-AST-13。検討の記録は [notes/visual/アイドルの候補.md](../../notes/visual/アイドルの候補.md)）:

1. `Tools/AssetConvert/` のスクリプトで、歩行と同じデータセットの BVH から立っている区間を切り出し、`.vrma` に変換する。
2. 切り出した区間を利用者に見せてから、`Assets/Motions/` の下に置く。
3. 適した区間が無ければ、D-AST-09 のとおり ChatVRM の `idle_loop.vrma` を置く。
4. 置いたら、§3.1 の表に場所を書き、検査の一覧に足す。

### 手順

1. `Tests/CheckAssets.ps1` を、一覧が空の形で作り、`RunTests.bat` に L1 の行を足す。行が PASS になることを確かめる（つなぎ方の確認）。
2. 上の検査の一覧を足す。
3. 下の「FAIL の確かめ方」で、無いファイルが名前で出て FAIL になることを確かめる。
4. `RunTests.bat` を回し、L1 の資材の検査の行が PASS になることを確かめる。
5. アイドルが置いてあれば、§3.1 の表の場所と検査の一覧が合っていることを確かめる。

### テストコード

検査スクリプトそのものが、受け入れ条件のテスト。スクリプトの形:

```powershell
# Tests/CheckAssets.ps1（Windows PowerShell 5.1 でも動く書き方にする。メッセージは ASCII）
param([string]$RepoRoot = (Split-Path -Parent $PSScriptRoot))
$ErrorActionPreference = 'Stop'
$problems = New-Object System.Collections.Generic.List[string]

# 43_assets 3.1: files that must exist
$requiredFiles = @(
    'Assets/Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm',
    'Assets/Characters/VRM1_Constraint_Twist_Sample/LICENSE.md',
    'Assets/Motions/Walk/walk_normal_002.vrma',
    'Assets/Motions/Walk/LICENSE.txt',
    'Assets/Motions/Walk/NOTICE.md',
    'Tools/AssetConvert/README.md',
    'Tools/AssetConvert/bvh_to_vrma.py',
    'Tools/AssetConvert/bvhlib.py',
    'Tools/AssetConvert/tpose_fit.py',
    'Tools/AssetConvert/source/dataset-1_walk_normal_002.bvh'
)
foreach ($file in $requiredFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $RepoRoot $file) -PathType Leaf)) { $problems.Add("missing file: $file") }
}
if (-not (Get-ChildItem -LiteralPath (Join-Path $RepoRoot 'Tools/AssetConvert/source') -File -Filter 'LICENSE*' -ErrorAction SilentlyContinue)) {
    $problems.Add('missing LICENSE in Tools/AssetConvert/source')
}
# 43_assets 3.1: folders that must contain glTF models
foreach ($folder in @('Assets/Environment/KayKit/Forest', 'Assets/Environment/KayKit/CityBuilderBits')) {
    $path = Join-Path $RepoRoot $folder
    if (-not (Test-Path -LiteralPath $path -PathType Container) -or -not (Get-ChildItem -LiteralPath $path -Recurse -File -Filter *.gltf)) {
        $problems.Add("missing glTF folder: $folder")
    }
    # 各 .gltf の buffers[].uri と images[].uri（data: 以外）を ConvertFrom-Json で読み、隣にあるかを調べる。無ければ "missing glTF reference: <パス>" を足す（実装は Tests/CheckAssets.ps1）
}

$problems | ForEach-Object { Write-Output "[CheckAssets] $_" }
if ($problems.Count -gt 0) { exit 1 }
Write-Output '[CheckAssets] all files of 43_assets 3.1 exist'
exit 0
```

FAIL の確かめ方（作業ツリーのファイルの名前を変えない）: 一時フォルダに、上の一覧のうち 1 つだけを欠いた木を作り（中身は空のファイルでよい）、`-RepoRoot` に渡して終了コード 1 と、欠いたファイルの名前の行が出ることを確かめる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| §3.1 の表のファイルがその場所にある | `Tests\RunTests.bat` を実行し、L1 の資材の検査の行が PASS になることを確かめる。上の「FAIL の確かめ方」で、1 つ欠けると FAIL になり、名前が出ることも確かめる | `Build/test-results.txt` の「L1 asset files and licenses」の行と、`Build/test-log.txt` の `[CheckAssets]` の行。FAIL の確かめ方の出力 |
| `RunTests.bat` の L1 で判定する | 同上。C++ のビルドが失敗したときも、この行が出ること | `Build/test-results.txt` |
| アイドルを置いたら検査の対象にする | アイドルを置いた変更で、§3.1 の表とスクリプトの一覧の両方に足し、検査が PASS になることを確かめる | `Build/test-results.txt` の該当行 |

### 先に要るもの

- C++ の単体テスト（FR-TST-02）と、`RunTests.bat` の L1 の仕組み
- アイドルの `.vrma` の用意（上の「アイドルの用意」。このまとまりの前に行う）

### 実装で確かめること

- `RunTests.bat` の `powershell` は Windows PowerShell 5.1。BOM の無い UTF-8 の `.ps1` は、5.1 では既定のコードページで読まれるので、スクリプトの中の文字（メッセージ、コメント）を ASCII だけにする（文字コードは UTF-8（BOM なし）のまま。[files-and-git](../../rules/files-and-git.md)）。
- 実行ポリシーで `.ps1` が止められないこと（`-ExecutionPolicy Bypass` を付ける）。
- このまとまりに着手したときに、アイドルが置かれているか。置かれていなければ、検査の一覧に入れずに進め（受け入れ条件は「作って置いたら」）、「アイドルの用意」が済んでいないことを報告に書く（実装のプロンプトの中では作らない）。

### 確認したいこと

なし（2026-11-22 の確認したことは、下の決めたことに移してある）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. アイドルは、このまとまりに着手する前に、別の作業として、`Tools/AssetConvert/` のスクリプトで立っている区間を切り出して作り、利用者に区間を見せてから置く。適した区間が無ければ、D-AST-09 のとおり ChatVRM の `idle_loop.vrma` を置く。2026-11-23 に、適した区間が無かったため `idle_loop.vrma` を置いた（D-AST-13）。
2. 検査スクリプトは PowerShell で書く（`RunTests.bat` が既に `powershell -NoProfile` を呼んでいて、追加の導入が要らない）。

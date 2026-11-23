# FR-AST-02 資材のライセンスとクレジットの明記

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [43_資材](../../仕様書/キャラクター/43_資材.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[43_資材](../../仕様書/キャラクター/43_資材.md) §2、§3.1、§3.4）、D-AST-01、D-AST-04、D-AST-05、D-AST-10（§3.4 の 4 つの検査だけを作る）、「権利（アイコン・フォント・3D モデル）」（NFR-08。[41_非機能](../../仕様書/品質/41_非機能.md)）、[batch-files](../../rules/batch-files.md) から作った。スクリプトは資材の同梱（FR-AST-01）の `Tests/CheckAssets.ps1` に足す。

### 受け入れ条件（仕様書のまま）

置き場所と書式は §3.4。`Tests/` に置く検査スクリプトを `RunTests.bat` の L1 で実行し、次を判定する: (1) §3.1 の表のファイルがその場所にある（FR-AST-01）。(2) `Assets/` の資材のフォルダごとに、名前が LICENSE で始まるファイルがある。(3) リポジトリ直下の README.md の資材の表に、そのフォルダへのリンクの行がある。(4) CC BY-NC のフォルダには NOTICE.md がある。作るのはこの 4 つの検査だけ。台帳（`Assets/LICENSES.json`）の検査は、「権利（アイコン・フォント・3D モデル）」（NFR-08。[41_非機能](../../仕様書/品質/41_非機能.md)）で別に作る（D-AST-10。2026-11-21 の「NFR-08 の判定にも、同じ検査を使う」を置き換えた）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| テスト | `Tests/CheckAssets.ps1`（足す） | — | FR-AST-01 の検査（(1)）に、(2)〜(4) を足す。資材のフォルダは、§3.1 の表の「場所」の列に書かれた `Assets/` の下のフォルダとして数え、スクリプトの中に一覧で持つ（決めたことの 2）。足りないものを、フォルダの名前と、どの検査かを付けて 1 行ずつ出す。1 つでもあれば終了コード 1 |
| テスト | `Tests/RunTests.bat` | — | 足すものは無い（FR-AST-01 で足した行「L1 asset files and licenses」が、同じスクリプトを回す） |
| 資材 | アイドルのフォルダ（作ったら） | — | LICENSE.txt（CC BY-NC 4.0）と NOTICE.md（使った BVH と区間）。README.md の資材の表に 1 行足す（§3.4 の 3）。代わりの `idle_loop.vrma` のときは、MIT の著作権表示と全文（§3.1） |

資材のフォルダの一覧（§3.1 の「場所」の列から写す）:

| 資材 | フォルダ |
|---|---|
| キャラクター | `Assets/Characters/VRM1_Constraint_Twist_Sample/` |
| 背景（Forest Nature Pack） | `Assets/Environment/KayKit/Forest/` |
| 背景（City Builder Bits） | `Assets/Environment/KayKit/CityBuilderBits/` |
| 歩行 | `Assets/Motions/Walk/` |
| アイドル | 置いたら足す |

検査の中身:

| 検査 | 判定 |
|---|---|
| (2) LICENSE で始まるファイル | フォルダの直下に、名前が `LICENSE` で始まるファイル（大文字小文字を区別しない。`LICENSE.md`、`LICENSE.txt`、`License.txt` のどれも当てはまる）が 1 つ以上ある |
| (3) README.md の表の行 | リポジトリ直下の `README.md` の「資材のクレジットとライセンス」の表のデータ行（見出しと区切りの行、表の外の文は数えない）のうち、リンク先（`](...)` の中）がそのフォルダか、そのフォルダの中のファイルである行が 1 つ以上ある。リンク先は、`README.md` の場所を基準に `.` と `..` を解いて正規化し、パスの区切りごとに前方から比べる（`./Assets/Motions/Walk/NOTICE.md` は当てはまり、`Assets/Motions/Walk/../../Environment/...` は歩行に当てはまらない。`Walk2` のような名前の前方一致も当てはまらない）。今の README.md は、フォルダの中の LICENSE.md や NOTICE.md にリンクしている（§3.4 の 3 で今の形を正式にした） |
| (4) CC BY-NC のフォルダの NOTICE.md | フォルダの LICENSE で始まるファイルの中に `Attribution-NonCommercial` か `CC BY-NC` があれば CC BY-NC のフォルダとし、直下に `NOTICE.md` があることを確かめる |

- 書式は 2026-11-21 の作業ツリーの形をそのまま正式とする（§3.4）。今の README.md の「資材のクレジットとライセンス」の表に、キャラクター、歩行、KayKit の 2 パックの 4 行がある（2026-11-22 に確かめた）。
- `Assets/Environment/KayKit/` の下の Forest と CityBuilderBits は、§3.1 の表の「場所」の列どおり、別の 2 つの資材のフォルダとして数える。
- 台帳（`Assets/LICENSES.json`）と、その検査は作らない。「権利（アイコン・フォント・3D モデル）」（NFR-08）の作業として別に作る（D-AST-10）。

### 手順

1. `Tests/CheckAssets.ps1` に資材のフォルダの一覧と、(2)〜(4) の検査を足す。
2. 下の「FAIL の確かめ方」で、それぞれの検査が FAIL になり、フォルダの名前が出ることを確かめる。
3. `RunTests.bat` を回し、L1 の資材の検査の行が PASS になることを確かめる。

### テストコード

足す部分の形（FR-AST-01 のスクリプトの続き。ASCII だけで書く）:

```powershell
$assetFolders = @(
    'Assets/Characters/VRM1_Constraint_Twist_Sample',
    'Assets/Environment/KayKit/Forest',
    'Assets/Environment/KayKit/CityBuilderBits',
    'Assets/Motions/Walk'
)
$readme = Get-Content -LiteralPath (Join-Path $RepoRoot 'README.md') -Encoding UTF8
$readmeLinks = $readme | Select-String -Pattern '\]\(([^)]+)\)' -AllMatches |
    ForEach-Object { $_.Matches } | ForEach-Object { $_.Groups[1].Value }

foreach ($folder in $assetFolders) {
    $path = Join-Path $RepoRoot $folder
    $licenses = @(Get-ChildItem -LiteralPath $path -File | Where-Object { $_.Name -like 'LICENSE*' })  # -like is case-insensitive
    if ($licenses.Count -eq 0) { $problems.Add("(2) no LICENSE* file: $folder") }                      # 43_assets 3.4 (1)
    if (-not ($readmeLinks | Where-Object { $_ -eq $folder -or $_.StartsWith("$folder/") })) {
        $problems.Add("(3) no row linking to the folder in README.md: $folder")                         # 43_assets 3.4 (3)
    }
    $isNonCommercial = $licenses | Where-Object {
        Select-String -LiteralPath $_.FullName -Pattern 'Attribution-NonCommercial|CC BY-NC' -Quiet
    }
    if ($isNonCommercial -and -not (Test-Path -LiteralPath (Join-Path $path 'NOTICE.md'))) {
        $problems.Add("(4) CC BY-NC folder without NOTICE.md: $folder")                                  # 43_assets 3.4 (2)
    }
}
```

FAIL の確かめ方（作業ツリーのファイルを変えない）: FR-AST-01 と同じく一時フォルダに最小の木（README.md と、資材のフォルダごとの空のファイル）を作り、`-RepoRoot` に渡して、次の 3 通りで終了コード 1 と、該当の行が出ることを確かめる。(2) 1 つのフォルダの LICENSE を置かない。(3) README.md の表から 1 行を消す。(4) LICENSE に `Attribution-NonCommercial` と書いたフォルダに NOTICE.md を置かない。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) §3.1 のファイルがある | FR-AST-01 と同じ検査 | `Build/test-results.txt` の「L1 asset files and licenses」の行 |
| (2) フォルダごとに LICENSE で始まるファイル | `Tests\RunTests.bat` の L1 の資材の検査。上の FAIL の確かめ方の (2) | 同上と、`Build/test-log.txt` の `[CheckAssets]` の行。FAIL の確かめ方の出力 |
| (3) README.md の表にフォルダへのリンクの行 | 同じ検査。FAIL の確かめ方の (3) | 同上 |
| (4) CC BY-NC のフォルダに NOTICE.md | 同じ検査。CC BY-NC かどうかは、フォルダの LICENSE の中身で見分ける。FAIL の確かめ方の (4) | 同上 |

### 先に要るもの

- 資材の同梱（FR-AST-01）

### 実装で確かめること

- 歩行の `LICENSE.txt` の先頭が `Attribution-NonCommercial 4.0 International` であること（2026-11-23 に確かめた）。ほかのフォルダの LICENSE に、この文字が誤って当たらないこと（KayKit の CC0、VRM Public License）。
- Windows PowerShell 5.1 の `Get-Content -Encoding UTF8` で、README.md の日本語の行を読めること（リンクの抜き出しは ASCII の部分だけを使う）。

### 確認したいこと

なし（2026-11-22 の確認したことは、下の決めたことに移してある）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. この要件では §3.4 の 4 つの検査だけを作り、台帳と NFR-08 の検査は NFR-08 の作業として別に作る（D-AST-10）。
2. 「資材のフォルダ」は、§3.1 の表の「場所」の列に書かれたフォルダとして数える。

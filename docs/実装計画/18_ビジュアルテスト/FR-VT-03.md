# FR-VT-03 セルルック（MToon）のビジュアルテスト

| 項目 | 内容 |
|---|---|
| まとまり | [18 ビジュアルテスト](../18_ビジュアルテスト.md) |
| 仕様書 | [44_ビジュアルテスト](../../仕様書/品質/44_ビジュアルテスト.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[44_ビジュアルテスト](../../仕様書/品質/44_ビジュアルテスト.md) §3.2）、D-TST-34、D-TST-35 から作った。着手するときに詳細にする。

要件: §3.2 の項目（MToon の項目）。

### 受け入れ条件（仕様書のまま）

§3.2 の全項目で、VRT と応答の検査が PASS

### 作るファイルとクラス（名前と役割だけ）

| 置き場所 | 足すもの | 役割 |
|---|---|---|
| `Tests/Scenes/visual/mtoon/` | シーンのファイルと、測る領域の JSON | シーン: VRM の上半身、Directional Light 1 つ。カメラは正面から。§3.2 の項目ごとに、Off・On・調整の上書きと応答の期待を項目の JSON に書く |
| `Tests/Images/Visual/mtoon/<項目>/` | `off.png`、`on.png`、`adjust.png`（候補） | 組の golden。承認は利用者が組ごとに行う（D-TST-26） |
| `Tests/Images/Visual/manifest.json` | `mtoon/<項目>` のキー | 組の承認と GPU、ドライバ |
| `Tests/tolerances.json` | 項目ごとの応答の閾値 | 最初は相対 5% の暫定値（D-TST-35） |
| `Tools/Make-VisualMtoonVariants.ps1`（新規） | 派生のモデルを作るスクリプト | MToon の値は VRM の `.meta`（`vrmMaterialOverrides`）にしか持てないため、`.vrm` のハードリンクと上書きを持つ `.meta` を項目ごとに作る。シーンの `m_Mesh` と `m_Materials` の GUID を、項目の上書きで差し替える |
| `Tools/Test-Images.ps1`（既存ファイルの変更） | 派生のモデルを作る呼び出し | 画像テストの前に `Make-VisualMtoonVariants.ps1` を呼ぶ |
| `.gitignore`（既存ファイルの変更） | `Tests/Data/Generated/` | 派生のモデルは生成物。`--visual-item` の経路は `--asset-root` を `Tests/Data` からの相対でしか受けず、`Build/` の下を指せないため、`Tests/Data/Generated/Mtoon` に置く |

コードは足さない（仕組みは「ビジュアルテストの仕組み」FR-VT-01）。項目の上書きに要るパラメータを、シーンのファイルか起動の引数で変えられないときは、その機能の要件の作り直しとして報告する。MToon の値はシーンのファイルでも起動の引数でも変えられないため、利用者の判断（2026-12-06「認めてマージ」）で、上の派生のモデルの方式を認めた。シーンか引数で MToon の値を変えられるようにする作り直しは、タスク一覧に回した。作り直したら、このスクリプトと生成物を外す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| §3.2 の全項目で、VRT と応答の検査が PASS | `pwsh -NoProfile -File Tools/Test-Images.ps1 -Filter "mtoon/"` | `Build/image-results.txt` の `mtoon/` の行がすべて PASS（未承認の組は NEW か CHANGED で、応答の検査は PASS） |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 先に要るもの

- ビジュアルテストの仕組み（FR-VT-01）
- VRM 1.0 の読み込み（FR-TOON-01）
- MToon のシェーディング（FR-TOON-02）
- トゥーンの描画経路とアルファ（FR-TOON-03）
- トゥーンのアウトライン（FR-TOON-04）

### 確認したいこと

- パラメータの値は、UniVRM の MToon の既定値と範囲から、効きが見やすい値を決めてシーンのファイルに持たせる（D-TST-35）。
- 閾値は相対 5% の暫定値で始め、測った値を見て決める（D-TST-35）。

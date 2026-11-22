# FR-TOD-04 空気遠近

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、D-TOD-04、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表（空気遠近の行）、[12_描画](../../仕様書/描画/12_描画.md)（D-RND-06、D-TOD-04）、D-ENG-59、D-TST-12、D-TOD-05、D-TOD-06 から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 画像テスト（D-TST-04 の画像テスト行）。
2. 40_検証 の「空気遠近（CPU の式との一致）≤ 2/255」（D-TOD-04 で受け入れ条件に入れた）。

### 作るファイルとクラス（名前と役割だけ）

方式は Hillaire 2020 のカメラ空間の Aerial Perspective（3D の LUT、32³）を 4 つ目の LUT として足し、不透明と透明に掛ける（D-TOD-04）。切り替えは、Volume のオーバーライド「Aerial Perspective」（カテゴリは Sky）に持たせた Enabled で行う（D-TOD-05、D-TOD-06）。Enabled が切れているとき、または Profile にこのオーバーライドが無いときは、2 つのパスを RenderGraph に足さない。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Sky/AerialPerspectivePasses.h/.cpp` | `AddAerialPerspectiveLutPass`、`AddAerialPerspectivePass` | カメラから見た距離ごとの透過率と散乱光を 32³ の 3D LUT に焼き、Deferred Lighting のあとの不透明の Scene Color に掛ける |
| RenderPipeline（変更） | 透明パス（パス 13） | — | 透明物にも同じ LUT を掛ける |
| RenderPipeline | `RenderPipeline/Sky/AerialPerspective.h/.cpp` | `SDEngine::RenderPipeline::AerialPerspective` | Volume のオーバーライド「Aerial Perspective」（カテゴリは Sky）。Enabled（bool のパラメータ）を持つ（D-TOD-05、D-TOD-06）。ほかのパラメータは、方式（D-TOD-04）を作るときに足す |
| シェーダ | `Runtime/Shaders/Sky/`: `AerialPerspectiveLut.hlsl`、`AerialPerspective.hlsl` | — | 大気散乱の式は `Sky/AtmosphereCommon.hlsli`（FR-RND-05）を使う |
| Tests | `Tests/Runtime.Tests/RenderPipeline/AerialPerspectiveTests.cpp` | — | 受け入れ条件 2（doctest の GPU のテスト。D-TST-11） |
| テストシーン | `Tests/Scenes/test_aerial_perspective.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1。遠くまで同じ箱を並べたシーン。テストシーンの一覧（FR-TST-04）に足す。細かい中身は着手時に決める |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）で `test_aerial_perspective` を `--compare <候補>` で描き、候補と比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| 2. CPU の式との一致 ≤ 2/255 | `AerialPerspectiveTests`: 距離と方向を変えた数点で、GPU の結果を読み戻し、CPU で同じ式を解いた値と比べる | `Build/test-log.txt` の doctest の結果 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (1)（切れる）: 前のテストシーン（`test_sky` の 3 つ、`test_time_of_day` の 4 つ、06 と 07 のテストシーン）では、Profile に Aerial Perspective のオーバーライドが無いので空気遠近は掛からず（D-TOD-06）、シーンを書き換えずに候補画像を変えない | `Build/test-results.txt` の L2 の行（前のシーンが候補のまま PASS） |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- 大気散乱の空と環境光（FR-RND-05）
- 太陽の向きへの空・影・環境光の追従（FR-TOD-03）
- クラスタードライトと透明パス（FR-RND-03。透明物に掛けるため）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 方式: Hillaire 2020 の Aerial Perspective の 3D LUT（32³）を 4 つ目の LUT として足し、不透明と透明に掛ける（D-TOD-04。12_描画 に書いてある）。
- 40_検証 の「空気遠近（CPU の式との一致）≤ 2/255」は判定に入れる（D-TOD-04）。
- 切り替えは、Volume のオーバーライド「Aerial Perspective」（カテゴリは Sky）に持たせた Enabled で行い、前のテストシーンでは切る（D-TOD-05、D-TOD-06。D-TST-12 の (1)）。前のテストシーンの Profile にはこのオーバーライドが無いので、書き換えない。
- 画像テストのシーンは、遠くまで同じ箱を並べた `test_aerial_perspective` をテストシーンの一覧（FR-TST-04）に足す。中身は着手時に決め、40_検証 §3.8 に書く（仕様書の変更）。

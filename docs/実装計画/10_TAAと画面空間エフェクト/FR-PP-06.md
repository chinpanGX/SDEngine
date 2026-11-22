# FR-PP-06 スクリーンスペース・レンズフレア

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-01、D-PP-05、§3.2）から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: 画像テスト。

要件: Screen Space Lens Flare。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h/.cpp` | `ScreenSpaceLensFlare` | Intensity、Tint、Bloom Mip、各フレアの倍率、Streaks |
| RenderPipeline | `RenderPipeline/PostProcess/ScreenSpaceLensFlarePass.h/.cpp` | `AddScreenSpaceLensFlarePass` | Bloom の縮小の段（Bloom Mip）から明るい所を取り出し、フレアと Streaks を作る。D-PP-01 の順で Bloom のあと、Uber の前。Bloom が無効（Intensity 0）のときは URP と同じ扱いにする（URP のソースで、Bloom が無効のときに縮小の段を作るかを確かめて合わせる） |
| RenderPipeline（変更） | `UberPass` | — | フレアを合成する（合成の位置は URP に合わせる） |
| シェーダ | `Runtime/Shaders/PostProcess/ScreenSpaceLensFlare.hlsl` | — | フレアと Streaks の式 |
| テストシーン | `test_pp_screen_space_lens_flare` | — | 受け入れ条件 1（FR-PP-01 で決めた共通のシーンの Profile を替え、画面の中に明るい光源を入れる） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ScreenSpaceLensFlareTests.cpp` | — | 光源の位置から決まるフレアの位置を CPU の式と比べて測る（記録だけ。D-PP-07）。Bloom が無効のときの扱いが URP と同じこと |

- 項目の全部、既定値、範囲は Unity URP 6.7 のドキュメントから一覧を作り、出典の URL を付ける（§3.2 の注）。
- `IsActive()` を実装し、効かないときはパスを足さない（FR-VOL-04）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）で `test_pp_screen_space_lens_flare` を描き、画像比較の CLI で候補と比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （40_検証 の暫定値の行）画素位置の計算（Lens Flare） | `ScreenSpaceLensFlareTests`: フレアの位置の誤差を測ってログに書く。合否には使わない（D-PP-07） | `Build/test-log.txt` の測定値 |
| （関連）Bloom が無効のとき | `ScreenSpaceLensFlareTests`: Bloom の Intensity を 0 にしたとき、確かめた URP の扱いのとおりになる | `Build/test-log.txt` の doctest の結果 |
| （関連）実行順 | 「Unity / URP と同じパラメータ名と実行順」（FR-PP-08）のテストで、位置が Bloom のあと | `Build/test-log.txt` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- Bloom・レンズ系の効果（FR-PP-02。Bloom の縮小の段）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、無効な効果のパス省略（FR-VOL-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 40_検証 の暫定値の行「画素位置の計算」の Lens Flare の分は、光源の位置から決まるフレアの位置を CPU の式と比べて測り、値を記録する。合否には使わない（D-PP-07）。
- Bloom が無効（Intensity 0）のときは URP と同じ扱いにする（URP のソースで、Bloom が無効のときに Lens Flare が縮小の段を作るかを確かめて合わせる）。

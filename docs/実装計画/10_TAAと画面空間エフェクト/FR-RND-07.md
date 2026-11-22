# FR-RND-07 GTAO と SSR

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2、D-RND-01、Q-TOON-04、Q-TOON-12）、[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注、[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §3.3、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表、D-ENG-59 から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: 画像テスト。
2. トゥーンに SSAO と SSR を掛けない設定（Render Pipeline Asset の「Toon: Receive SSAO」「Toon: Receive SSR」。既定は両方 false。トゥーンの画素は Deferred Lighting で使うステンシルで見分ける。[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注）: GTAO と SSR を有効にしたシーンで、false のとき、トゥーンの画素の AO 係数が 1、SSR の寄与が 0（読み戻して判定）。true のとき、1 でない画素がある。

要件: Hi-Z、GTAO、SSR（Screen Space Ambient Occlusion / Screen Space Reflection オーバーライド）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/ScreenSpace/DepthPyramidPass.h/.cpp` | `AddDepthPyramidPass` | パス 4（Depth Pyramid（Hi-Z））。Depth から HZB を作る。SSR と GTAO が使う |
| RenderPipeline | `RenderPipeline/ScreenSpace/GtaoPass.h/.cpp` | `AddGtaoPass` | パス 5（GTAO）。Depth と Normal から半解像度の AO を作り、Deferred Lighting に渡す |
| RenderPipeline | `RenderPipeline/ScreenSpace/SsrPass.h/.cpp` | `AddSsrPass` | パス 12（SSR）。前のフレームの色（再投影）と HZB から鏡面の間接光を求める |
| RenderPipeline | `RenderPipeline/ScreenSpace/ScreenSpaceAmbientOcclusion.h/.cpp` | `ScreenSpaceAmbientOcclusion` | オーバーライド（Mode = GTAO。§3.3）。項目、既定値、範囲は URP 6.7 のドキュメントのとおりにし、出典の URL を付ける（D-CNV-06）。URP で Volume のオーバーライドでないものは、名前だけ URP に合わせる |
| RenderPipeline | `RenderPipeline/ScreenSpace/ScreenSpaceReflection.h/.cpp` | `ScreenSpaceReflection` | オーバーライド。項目の決め方は Screen Space Ambient Occlusion と同じ |
| RenderPipeline（変更） | Deferred Lighting | — | AO と SSR の寄与を受ける。「Toon: Receive SSAO」「Toon: Receive SSR」が false のときは、トゥーンの画素（ステンシル。Q-TOON-12）で AO を 1、SSR を 0 にする。2 つの bool は「Render Pipeline Asset の Inspector」（FR-INS-09）で作ったものを読む |
| シェーダ | `Runtime/Shaders/ScreenSpace/`: `DepthPyramid.hlsl`、`Gtao.hlsl`、`Ssr.hlsl` | — | 各パスの式 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ToonScreenSpaceTests.cpp` | — | 受け入れ条件 2（AO 係数と SSR の寄与を読み戻す） |
| テストシーン | `Tests/Scenes/test_gtao_ssr.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1、2。床の反射と物陰がある背景にトゥーンのキャラを置いたシーン。テストシーンの一覧（FR-TST-04）に足す。細かい中身は着手時に決める |

- 各オーバーライドの `IsActive()` を実装し、効かないときはパスを足さない（FR-VOL-04）。
- GTAO の Async Compute への振り分けは「Async Compute へのパス振り分け」（FR-RG-08）で行う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）で GTAO と SSR を有効にした `test_gtao_ssr` を描き、`--compare <候補>` で比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| 2. false: トゥーンの AO = 1、SSR = 0 / true: 1 でない画素がある | `ToonScreenSpaceTests`: 2 つの bool を false と true で描き、トゥーンの画素（ステンシルで選ぶ）の AO 係数と SSR の寄与を読み戻して判定する | `Build/test-log.txt` の doctest の結果 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、Render Pipeline Asset の Inspector（FR-INS-09）
- トゥーンの描画経路とアルファ（FR-TOON-03。トゥーンの画素のステンシル）
- TAA とジッタ（FR-RND-06。前のフレームの色と再投影）
- 無効な効果のパス省略（FR-VOL-04）、ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Screen Space Ambient Occlusion と Screen Space Reflection の項目、既定値、範囲は、URP 6.7 のドキュメントのとおりにし、出典の URL を付ける（D-CNV-06）。URP で Volume のオーバーライドでないものは、名前だけ URP に合わせる。
- 画像テストのシーンは、床の反射と物陰がある背景にトゥーンのキャラを置いた `test_gtao_ssr` をテストシーンの一覧（FR-TST-04）に足し、受け入れ条件 1、2 で使う。中身は着手時に決め、40_検証 §3.8 に書く（仕様書の変更）。

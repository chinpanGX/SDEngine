# FR-GI-07-SER SER によるトレースの並べ替え

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [任意/描画](../../仕様書/任意/描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[任意/描画](../../仕様書/任意/描画.md) §2、§3.3）、D-ENG-04、D-GI-08、D-ENG-52、D-TST-09、U-03、U-09、[40_検証](../../仕様書/品質/40_検証.md) §3.5、規約から作った。任意で、完成の定義に入らない（U-09）。SER が使える環境でのみ作り、判定する。1 つのプロンプトの実装では作らず、補足に「保留: 任意。99 で利用者が決める」と書いて先へ進む（D-PH-19）。

### 受け入れ条件（仕様書のまま）

SER は「SER が使える環境でのみ」判定する（U-09）。使えない環境ではスキップ。01 の「PIX で前後を記録する」は、自前の計測での判定に替える（U-03-3）。SER が使える環境でだけ、

- (a) SER あり / なしの画像が、画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）の範囲内、
- (b) GPU フレーム時間（`test_sponza`、1080p。[40_検証](../../仕様書/品質/40_検証.md) §3.5 の測り方）で、SER ありが SER なしの ≤ 105%。

105% は暫定値（案）で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。開発機（RTX 3060 Ti）で SER が使えるかは、実装中に `CheckFeatureSupport` で確かめて記録する（同上）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/RaytracingSupport.h/.cpp`（FR-GI-01 で作ったもの。足す） | `SupportsShaderExecutionReordering()` | `CheckFeatureSupport` で SER（SM 6.9）が使えるかを確かめ、起動ログに書く |
| RenderHardwareInterface | `RenderHardwareInterface/ShaderCompiler.h/.cpp`（足す） | — | SM 6.9 のターゲットでコンパイルできるようにする |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheTracePass.h/.cpp`（変える） | — | SER あり版を選べるようにする。使えない環境では SER なし版だけを使う |
| シェーダ | `Runtime/Shaders/SurfaceCache/Trace.hlsl`（変える）、または SER あり版のシェーダ | — | 当たった先のマテリアルなどで並べ替えてからシェーディングする（書き方は「確認したいこと」の 1 の答えで決める。置き場所は D-ENG-52） |
| テスト | `RunTests.bat` の行、または `Tests/Runtime.Tests/RenderPipeline/SerTests.cpp` | — | (a)、(b)。使えない環境では理由付きの SKIP を出す（SKIP は合格に数えない。[40_検証](../../仕様書/品質/40_検証.md) §3.5） |

- Sponza は `Tools/GetSponza.ps1` で `Tests/Data/Sponza/` に取る。無いときは理由を付けて SKIP にする（D-TST-09）。
- 作るかどうかを聞く前に、開発機で SER が使えるか（`CheckFeatureSupport`）と、SM 6.9 の SER を compute の `RayQuery` で使えるかを調べ、結果を添えて聞く。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| SER が使えるかの記録 | 起動ログの `CheckFeatureSupport` の結果を記録する | `Build/test-log.txt`、記録 |
| (a) SER あり / なしの画像が範囲内 | 使える環境で、同じシーンを 2 つの版で描いて比べる。使えなければ SKIP | `Build/test-results.txt` の行（PASS / FAIL / SKIP） |
| (b) GPU フレーム時間 ≤ 105%（暫定） | `test_sponza`、1080p で 2 つの版を測り、比を記録する。使えなければ SKIP | 記録した値 |

### 先に要るもの

- GI の Async Compute 実行（FR-GI-07）、SCGI のキャッシュ本体（FR-GI-03）
- 完成の定義の必須の要件がすべて終わっていること（任意/描画 §1）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

なし（2 つとも、利用者に聞く項目のため残した）。

### 確認したいこと（利用者に聞く）

1. **SER と、compute の `RayQuery`（D-GI-01、D-ENG-04）の組み合わせ。** SM 6.9 の SER の並べ替え（`MaybeReorderThread`）は、レイ生成シェーダでしか使えない見込みで、今の Trace（compute の `RayQuery`）のままでは並べ替えられないおそれがある。（おすすめ: 着手時に SM 6.9 の仕様で確かめる。そのとおりなら、SER あり版だけ Trace をレイ生成シェーダ（`DispatchRays`）で書き、SER なし版は compute のまま (a)(b) で比べる。D-GI-01 を変えることになるので、先に利用者に聞く）
2. **作るかどうか。** 最後の人の確認（[99](../99_人の確認.md)）で利用者が決める。開発機の `CheckFeatureSupport` の結果を添える（D-PH-19）。作ると決めたら、受け入れ条件を仕様書に書いてから、別の実行で作る。

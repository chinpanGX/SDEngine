# FR-RND-02 固定露出と暫定トーンマップ

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、D-PP-06（PBR Neutral の前倒し）、D-CNV-04（物理単位 ＋ EV100 ＋ プリエクスポージャ）、D-ENG-52（シェーダの置き場所）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

確定: PBR Neutral が公式サンプル実装と一致する（≤ 2/255。D-TST-04）。EV100 から露出係数を求める CPU の式と、GPU から読み戻した値が、相対誤差 ≤ 1e-5 で一致する（float の同じ式なので値を絞れる）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/Components/Camera.h`（足す） | `SDEngine::Scene::Camera` | 物理カメラの値（絞り N、シャッター速度 t [s]、ISO S）を足す。Exposure のオーバーライド（FR-PP-03）ができたら、その Physical Camera モードに移す |
| RenderPipeline | `RenderPipeline/Exposure.h/.cpp` | `SDEngine::RenderPipeline::ComputeEv100()`、`ComputeExposureFromEv100()` | EV100 = log2(N² / t × 100 / S)、露出係数 = 1 / (1.2 × 2^EV100)（HDRP と Frostbite の式）。GPU と同じ float の式にする |
| RenderPipeline | `RenderPipeline/Passes/TonemapPass.h/.cpp` | `SDEngine::RenderPipeline::TonemapPass` | Scene Color（HDR）に固定露出を掛け、PBR Neutral で出力の形式に変える暫定のパス。露出はこのパスで掛け、プリエクスポージャは FR-PP-03 で入れる。「PP パイプラインの骨格と基本トーンマップ」（FR-PP-01）ができたら、その Tonemapping に置き換える（D-PP-06） |
| シェーダ | `Runtime/Shaders/PbrNeutral.hlsli` | `PbrNeutralToneMapping` | Khronos PBR Neutral。FR-PP-01 の Tonemapping でも同じ関数を使う |
| シェーダ | `Runtime/Shaders/Tonemap.hlsl` | `VSMain`、`PSMain` | 露出と PBR Neutral を掛けるフルスクリーンのパス |
| シェーダ | `Runtime/Shaders/ExposureReadback.hlsl` | `CSMain` | GPU で求めた露出係数をバッファに書き、読み戻すテスト用のシェーダ |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PbrNeutralTests.cpp` | — | KhronosGroup/ToneMapping のサンプルの式を CPU に写した参照と、GPU の出力（入力の色の並びを描いて読み戻す）を比べる。写した元の取得日とコミットをコメントに書く |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ExposureTests.cpp` | — | EV100 の値の並びで、CPU の式と GPU から読み戻した値を比べる |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- パスはパス表（D-RND-01）の 15「Post Process」の位置に置く。FR-RND-01 の `DeferredRenderer` が登録する。
- Camera に足す 3 つの値は、基本コンポーネントの Inspector 表示（FR-INS-05）の Camera の行にも出す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| PBR Neutral が公式サンプル実装と一致（≤ 2/255） | 入力の HDR 値の並び（0 から白飛びまで）を GPU で変換して読み戻し、公式サンプル実装を CPU に写した値と各チャンネルで比べる（doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の該当行と、最大誤差 |
| EV100 の露出係数が CPU と GPU で相対誤差 ≤ 1e-5 | EV100 の値の並びで、CPU の式の値と、`ExposureReadback.hlsl` で GPU から読み戻した値を比べる（doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の該当行と、最大の相対誤差 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）
- C++ の単体テスト（FR-TST-02）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Camera の行）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Exposure のオーバーライド（FR-PP-03）ができるまでは、Camera コンポーネントに絞り・シャッター速度・ISO を持たせる。EV100 = log2(N² / t × 100 / S)、露出係数 = 1 / (1.2 × 2^EV100)（HDRP と Frostbite の式）。FR-PP-03 で Exposure の Physical Camera モードに移す。
2. 露出は暫定のトーンマップのパスで掛ける。プリエクスポージャは FR-PP-03 で入れる。
3. 比べる参照は、KhronosGroup/ToneMapping のサンプルの式を、取得した日付とコミットを記録して CPU に写す。

# FR-RND-02 固定露出と暫定トーンマップ

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBR ライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、D-PP-06（PBR Neutral の前倒し）、D-CNV-04（物理単位 ＋ EV100 ＋ プリエクスポージャ）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

確定: PBR Neutral が公式サンプル実装と一致する（≤ 2/255。D-TST-04）。EV100 から露出係数を求める CPU の式と、GPU から読み戻した値が、相対誤差 ≤ 1e-5 で一致する（float の同じ式なので値を絞れる）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Exposure.h/.cpp` | `SDEngine::RenderPipeline::ComputeExposureFromEv100()` | EV100 から露出係数を求める CPU の式。GPU と同じ float の式にする |
| RenderPipeline | `RenderPipeline/Passes/TonemapPass.h/.cpp` | `SDEngine::RenderPipeline::TonemapPass` | Scene Color（HDR）に固定露出を掛け、PBR Neutral で出力の形式に変える暫定のパス。「PP パイプラインの骨格と基本トーンマップ」（FR-PP-01）ができたら、その Tonemapping に置き換える（D-PP-06） |
| シェーダ | `PbrNeutral.hlsli` | `PbrNeutralToneMapping` | Khronos PBR Neutral。FR-PP-01 の Tonemapping でも同じ関数を使う |
| シェーダ | `Tonemap.hlsl` | `VSMain`、`PSMain` | 露出と PBR Neutral を掛けるフルスクリーンのパス |
| シェーダ | `ExposureReadback.hlsl` | `CSMain` | GPU で求めた露出係数をバッファに書き、読み戻すテスト用のシェーダ |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PbrNeutralTests.cpp` | — | 公式サンプル実装を CPU に写した参照と、GPU の出力（入力の色の並びを描いて読み戻す）を比べる |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ExposureTests.cpp` | — | EV100 の値の並びで、CPU の式と GPU から読み戻した値を比べる |

- シェーダのファイルの置き場所は、[FR-RHI-02](../01_画面クリアと三角形/FR-RHI-02.md) の確認したいこと 3 で決まる。
- パスはパス表（D-RND-01）の 15「Post Process」の位置に置く。FR-RND-01 の `DeferredRenderer` が登録する。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| PBR Neutral が公式サンプル実装と一致（≤ 2/255） | 入力の HDR 値の並び（0 から白飛びまで）を GPU で変換して読み戻し、公式サンプル実装を CPU に写した値と各チャンネルで比べる（L1） | `Build/test-results.txt` の該当行と、最大誤差 |
| EV100 の露出係数が CPU と GPU で相対誤差 ≤ 1e-5 | EV100 の値の並びで、CPU の式の値と、`ExposureReadback.hlsl` で GPU から読み戻した値を比べる（L1） | `Build/test-results.txt` の該当行と、最大の相対誤差 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）
- C++ の単体テスト（FR-TST-02）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **物理カメラの値の持ち主と、EV100 から露出係数への式。** 仕様書は「物理カメラによる固定露出」とだけ書き、絞り・シャッター速度・ISO をどこに持つか（Camera コンポーネントか、Default Profile の Exposure か）と、式を決めていない。Exposure のオーバーライド（FR-PP-03）は「ポストプロセス」で作る。おすすめ: FR-PP-03 ができるまでは、Camera コンポーネントに絞り・シャッター速度・ISO を持たせ、EV100 = log2(N² / t × 100 / S)、露出係数 = 1 / (1.2 × 2^EV100)（HDRP と Frostbite の式）にする。FR-PP-03 で Exposure の Physical Camera モードに移す。
2. **露出をどこで掛けるか。** D-CNV-04 と D-PP-04 はプリエクスポージャ（ライティングに露出を掛ける）を決めているが、プリエクスポージャは Exposure（FR-PP-03）の要件にある。おすすめ: このパスでは暫定のトーンマップのパスで掛け、プリエクスポージャは FR-PP-03 で入れる。
3. **比べる「公式サンプル実装」の版。** おすすめ: Khronos の PBR Neutral の公式リポジトリ（KhronosGroup/ToneMapping）のサンプルの式を、取得した日付とコミットを記録して CPU に写す。

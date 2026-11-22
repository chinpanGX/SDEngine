# FR-TOON-02 MToon のシェーディング

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 とその注、§1 の「先に要るもの」）、D-TOON-04、Q-TOON-03、Q-TOON-06、D-TOON-09（SH9 ができるまで定数の環境光）、D-TST-07、置き場所（D-ENG-52、D-TST-09、D-ENG-59）、D-TST-11、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

(1) 画像テスト（D-TST-04 の画像テスト行）。(2) シェーディング関数を C++ と HLSL の共通ヘッダに置き、CPU 参照実装との一致 ≤ 1e-5（L1。Q-TOON-06）。(3) GPU のシェーディング結果を読み戻し、CPU 参照実装と成分ごとに比べる: \|gpu − cpu\| ≤ 1e-4 × max(1, \|cpu\|)（1 未満は絶対誤差、1 以上は相対誤差。GPU の浮動小数の誤差のぶん、(2) より緩い）。暫定値（案）で進め、測った最大誤差を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。(4) UniVRM（URP の MToon10）で同じモデルを表示して見比べる（L3。D-TOON-04、D-TST-07）のは、`test_toon` の 1 シーンだけを、最後の人の確認で 1 回行う。ほかの MToon の条件は (1)〜(3) で判定する

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| 共通ヘッダ（C++ と HLSL） | `Runtime/Shaders/MToonShading.h` | `MToonShade()` ほか | Lit / Shade の色、Shading Shift / Shading Toony、影の受け、GI Equalization、Emission、MatCap、Parametric Rim、Rim Lighting Mix の式。C++ と HLSL の両方がそのまま読む（Q-TOON-06）。C++ の RenderPipeline と Tests は `Runtime/Shaders/` を include のパスに足して読む |
| RenderPipeline | `RenderPipeline/Toon/MToonReference.h/.cpp` | `SDEngine::RenderPipeline::MToonReference` | 共通ヘッダを C++ で呼ぶ CPU 参照実装。double でも計算できるようにする |
| RenderPipeline | `RenderPipeline/Toon/MToonMaterialGpu.h/.cpp` | `SDEngine::RenderPipeline::MToonMaterialGpu` | `MToonMaterialDesc`（FR-TOON-01）の値と、テクスチャの bindless の番号と `KHR_texture_transform` を GPU に置く |
| RenderPipeline | `RenderPipeline/Toon/ToonAmbient.h/.cpp` | `SDEngine::RenderPipeline::ToonAmbient` | GI Equalization に渡す環境光。SH9 ができるまでは、Deferred 描画の骨格（FR-RND-01）の IBL のスタブと同じ一様な放射輝度を、SH9 の L0 の係数の形で返す。「大気散乱の空と環境光」（FR-RND-05）のあとで SH9 に差し替える（D-TOON-09）。式は変えない |
| RenderPipeline | `RenderPipeline/Toon/ToonLightInput.h` | `SDEngine::RenderPipeline::ToonLightInput` | ライトの色と強さ（物理単位。D-CNV-04）に露出を掛けた値を MToon の式に渡す。Lit と同じ露出の基準で見えるようにする |
| シェーダ | `Runtime/Shaders/MToon.hlsl` | `VSMain`、`PSMain` | 共通ヘッダを読んで MToon を描く。描画経路はトゥーンの描画経路とアルファ（FR-TOON-03）で作る |
| シェーダ | `Runtime/Shaders/MToonReadback.hlsl` | `CSMain` | テスト用。入力の並びに共通ヘッダの関数を掛け、結果をバッファに書く |
| テスト | `Tests/Runtime.Tests/RenderPipeline/MToonShadingTests.cpp` | — | (2) 共通ヘッダの C++ の float の結果と、CPU 参照実装（double）を比べる。(3) GPU の結果を読み戻して比べる（doctest の GPU のテスト。D-TST-11） |
| テストシーン | `Tests/Scenes/test_toon.scene` | — | 同梱のモデルを T ポーズのまま原点に置き、Directional ライト 1 灯と Point ライト 1 灯。カメラは正面の上半身と全身の 2 つ。L3 の UniVRM との見比べも同じ配置にする |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- UV アニメーションは作らない（Q-TOON-03）。
- 物理単位のライトに露出を掛けて MToon の式に渡す形は、UniVRM との見比べ（L3）で最後に確かめる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) 画像テスト | ヘッドレス実行（FR-TST-01）で `test_toon` の 2 つのカメラを描き、候補（`Tests/Images/test_toon*.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| (2) 共通ヘッダの CPU 一致 ≤ 1e-5 | 入力の並び（法線、光の向き、各係数の端と中）で、共通ヘッダの値と CPU 参照実装を比べる（L1） | `Build/test-results.txt` の該当行 |
| (3) GPU と CPU の差 ≤ 1e-4 × max(1, \|cpu\|) | 同じ入力の並びを `MToonReadback.hlsl` で計算して読み戻し、成分ごとに比べる。測った最大誤差を記録する（暫定値） | `Build/test-results.txt` の該当行と、最大誤差 |
| (4) UniVRM との見比べ（L3） | 最後の人の確認で 1 回行う（[99_人の確認](../99_人の確認.md)）。この要件では行わない | — |

### 先に要るもの

- VRM 1.0 の読み込み（FR-TOON-01）
- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03）、影（CSM・シャドウアトラス）（FR-RND-04）、固定露出と暫定トーンマップ（FR-RND-02）
- テストシーンの一覧（FR-TST-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_toon` は、同梱のモデルを T ポーズのまま原点に置き、Directional ライト 1 灯と Point ライト 1 灯、カメラは正面の上半身と全身の 2 つ。L3 の UniVRM との見比べも同じ配置にする。
2. SH9 ができるまでの定数の環境光は、FR-RND-01 の IBL のスタブと同じ一様な放射輝度を、SH9 の L0 の係数の形で渡す（差し替えのときに式を変えずに済む）。
3. ライトの色と強さに露出を掛けた値を MToon の式に渡し、Lit と同じ露出の基準で見えるようにする。UniVRM との見比べ（L3）で最後に確かめる。

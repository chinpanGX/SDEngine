# FR-RND-01 Deferred 描画の骨格

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、パス構成（D-RND-01）、GBuffer（D-RND-02。Depth の形式は D-RND-10）、Lit マテリアルと BRDF（D-RND-03）、Q-TOON-12、置き場所（D-ENG-52、D-TST-09、D-ENG-59）、Material のファイル（D-ENG-60）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

確定: ホワイトファーネステスト（`test_furnace`。球と背景の輝度差 ≤ 2%。D-TST-04）。IBL がスタブの段階では、IBL のスタブが一様な定数の放射輝度（白、L = 1）を返し、拡散も鏡面も同じ定数の環境を受ける形で判定する。DFG LUT とマルチスキャッタリング補償がそろうのは大気散乱の空と環境光（FR-RND-05）なので、それまでに ≤ 2% に入らないときの扱いは暫定の扱い（案）で進める: 値を記録して「実装済み・未検証」に留め、FR-RND-05 のあとで同じテストを判定する。最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。画像テスト

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/DeferredRenderer.h/.cpp` | `SDEngine::RenderPipeline::DeferredRenderer` | パス表（D-RND-01）の順に、今あるパスを RenderGraph に `AddPass` で登録する（URP の UniversalRenderer 相当）。まだ無いパスは登録しない |
| RenderPipeline | `RenderPipeline/GBuffer.h/.cpp` | `SDEngine::RenderPipeline::GBufferTargets` | GBuffer0〜3、Motion Vectors、Depth（Reverse-Z、`D32_FLOAT_S8X24_UINT`。D-RND-10）を D-RND-02 の形式で RenderGraph の一時リソースとして作る |
| RenderPipeline | `RenderPipeline/Passes/DepthPrepass.h/.cpp` | `SDEngine::RenderPipeline::DepthPrepass` | パス 1。不透明のメッシュの深度だけを書く（トゥーンの物体も入れる。Q-TOON-12）。ステンシルは 0 で消しておき、トゥーンの印はトゥーンの描画経路とアルファ（FR-TOON-03）で書く |
| RenderPipeline | `RenderPipeline/Passes/GBufferPass.h/.cpp` | `SDEngine::RenderPipeline::GBufferPass` | パス 2。Lit マテリアルを GBuffer0〜3 に書き、モーションベクトルも出す。GBuffer0 の A の Material Flags は URP の Deferred と同じビットの割り当てにする |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.h/.cpp` | `SDEngine::RenderPipeline::DeferredLightingPass` | パス 8。GBuffer から Scene Color（HDR）を作る。Shadows / PunctualLights / IBL / GI はスタブ。ステンシルの印でトゥーンの画素を飛ばす（Q-TOON-12、D-RND-10） |
| RenderPipeline | `RenderPipeline/LitMaterial.h/.cpp` | `SDEngine::RenderPipeline::LitMaterialGpu` | Lit マテリアル（D-RND-03）の定数とテクスチャの bindless の番号を GPU に置く |
| RenderPipeline | `RenderPipeline/FrameConstants.h` | `SDEngine::RenderPipeline::FrameConstants` | ビュー射影と、前フレームのビュー射影・ワールド行列（モーションベクトル用） |
| Asset | `Asset/LitMaterialDesc.h/.cpp` | `SDEngine::Asset::LitMaterialDesc` | Lit マテリアルの CPU 側のデータ（Base Color / Metallic / Smoothness / Normal / Occlusion / Emission。粗さは Smoothness。D-CNV-05） |
| Asset | `Asset/MaterialLoader.h/.cpp` | `SDEngine::Asset::LoadMaterial()` | Material のファイル（`.mat`。D-ENG-60）を rapidyaml で読み、`LitMaterialDesc` を返す。`--- !u!21 &2100000` の `m_Shader` が内蔵の Lit の固定 GUID であることを確かめ、`m_SavedProperties` の `m_TexEnvs` / `m_Floats` / `m_Colors` を URP の Lit のプロパティ名（`_BaseMap`、`_BaseColor`、`_Metallic`、`_Smoothness` など）で引く。Asset は Core だけを参照し、RenderPipeline が `LitMaterialDesc` を受け取って `LitMaterialGpu` を作る（D-ENG-60） |
| シェーダ | `Runtime/Shaders/DepthPrepass.hlsl`、`GBuffer.hlsl`、`DeferredLighting.hlsl` | `VSMain`、`PSMain` | 各パスのシェーダ |
| シェーダ | `Runtime/Shaders/Brdf.hlsli` | `DiffuseLambert`、`SpecularGgx`、`VisibilitySmithHeightCorrelated`、`FresnelSchlick` | D-RND-03 の BRDF。マルチスキャッタリング補償と Specular Occlusion の入口は置き、DFG LUT は FR-RND-05 で足す |
| シェーダ | `Runtime/Shaders/GBufferEncoding.hlsli` | `EncodeNormalOct24`、`DecodeNormalOct24`、Material Flags の定数 | 法線の八面体エンコードを 24bit に詰める（D-RND-02）。Material Flags のビットは URP の Deferred と同じ |
| シェーダ | `Runtime/Shaders/LightingStubs.hlsli` | `SampleIblStub` ほか | IBL のスタブ（白、L = 1 の一様な放射輝度）。Shadows / PunctualLights / GI のスタブ |
| テスト | `Tests/Runtime.Tests/RenderPipeline/GBufferEncodingTests.cpp` | — | 八面体エンコードの往復と、Material Flags の詰め方を CPU で確かめる |
| テスト | `Tests/Runtime.Tests/Asset/MaterialLoaderTests.cpp` | — | `.mat` を読んだ `LitMaterialDesc` の値が、ファイルに書いた値と一致することを CPU で確かめる |
| テストシーン | `Tests/Scenes/test_furnace.scene` | — | 一様な白い環境に、Base Color 白、Metallic 0 と 1、Smoothness 0 / 0.5 / 1 の組み合わせの 6 つの球を並べる（[40_検証](../../仕様書/品質/40_検証.md) §3.8）。球のマテリアルは `.mat`（D-ENG-60）で持つ。カメラは固定 |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- モーションベクトルは Unity と同じく、今のフレームの位置 − 前のフレームの位置を UV の単位で書く（TAA とジッタ（FR-RND-06）で使う）。
- glTF メッシュの簡易描画（FR-RHI-06）の仮の簡易ライティングは、このパス構成に置き換える。
- 描画データは ECS から取り出したもの（FR-ECS-04）を使い、パスは ECS を直接見ない。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| ホワイトファーネステスト（輝度差 ≤ 2%） | ヘッドレス実行（FR-TST-01）で `test_furnace` を描き、球ごとに、球の画素と背景の画素の平均輝度の差を測って記録する。どれかが ≤ 2% に入らなければ、値を記録して「実装済み・未検証」に留め、FR-RND-05 のあとで同じテストを判定する | `Build/test-results.txt` の該当行と、球ごとの輝度差 |
| 画像テスト | `test_furnace` の画像を候補（`Tests/Images/test_furnace.png`）と比べる（`Runtime.exe --compare`。D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする（`--gpu-validation`） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）Material の読み込み | `MaterialLoaderTests`（L1） | `Build/test-results.txt` の該当行 |
| （補助）モーションベクトル | 既知の速さで動かした物体を 2 フレーム描き、Motion Vectors を読み戻して UV の単位の差と比べる（doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- glTF メッシュの簡易描画（FR-RHI-06）、bindless とテクスチャ読み込み（FR-RHI-04）
- Render Graph のパス登録（FR-RG-01）、実行順とバリアの自動決定（FR-RG-02）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Depth は `D32_FLOAT_S8X24_UINT` にし、ステンシルでトゥーンの画素を飛ばす（D-RND-10 で仕様書は直してある）。
2. GBuffer0 の A の Material Flags は、URP の Deferred の Material Flags と同じビットの割り当てにする。
3. `test_furnace` は、Base Color 白、Metallic 0 と 1、Smoothness 0 / 0.5 / 1 の組み合わせの 6 つの球を並べ、球ごとに輝度差を記録する。
4. モーションベクトルは、今のフレームの位置 − 前のフレームの位置を UV の単位で書く（Unity と同じ）。

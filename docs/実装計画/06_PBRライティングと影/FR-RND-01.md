# FR-RND-01 Deferred 描画の骨格

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBR ライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、パス構成（D-RND-01）、GBuffer（D-RND-02）、Lit マテリアルと BRDF（D-RND-03）、Q-TOON-12、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

確定: ホワイトファーネステスト（`test_furnace`。球と背景の輝度差 ≤ 2%。D-TST-04）。IBL がスタブの段階では、IBL のスタブが一様な定数の放射輝度（白、L = 1）を返し、拡散も鏡面も同じ定数の環境を受ける形で判定する。DFG LUT とマルチスキャッタリング補償がそろうのは大気散乱の空と環境光（FR-RND-05）なので、それまでに ≤ 2% に入らないときの扱いは暫定の扱い（案）で進める: 値を記録して「実装済み・未検証」に留め、FR-RND-05 のあとで同じテストを判定する。最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。画像テスト

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/DeferredRenderer.h/.cpp` | `SDEngine::RenderPipeline::DeferredRenderer` | パス表（D-RND-01）の順に、今あるパスを RenderGraph に `AddPass` で登録する（URP の UniversalRenderer 相当）。まだ無いパスは登録しない |
| RenderPipeline | `RenderPipeline/GBuffer.h/.cpp` | `SDEngine::RenderPipeline::GBufferTargets` | GBuffer0〜3、Motion Vectors、Depth（Reverse-Z）を D-RND-02 の形式で RenderGraph の一時リソースとして作る |
| RenderPipeline | `RenderPipeline/Passes/DepthPrepass.h/.cpp` | `SDEngine::RenderPipeline::DepthPrepass` | パス 1。不透明のメッシュの深度だけを書く（トゥーンの物体も入れる。Q-TOON-12） |
| RenderPipeline | `RenderPipeline/Passes/GBufferPass.h/.cpp` | `SDEngine::RenderPipeline::GBufferPass` | パス 2。Lit マテリアルを GBuffer0〜3 に書き、モーションベクトルも出す |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.h/.cpp` | `SDEngine::RenderPipeline::DeferredLightingPass` | パス 8。GBuffer から Scene Color（HDR）を作る。Shadows / PunctualLights / IBL / GI はスタブ。トゥーンの画素は飛ばす（Q-TOON-12） |
| RenderPipeline | `RenderPipeline/LitMaterial.h/.cpp` | `SDEngine::RenderPipeline::LitMaterialGpu` | Lit マテリアル（D-RND-03）の定数とテクスチャの bindless の番号を GPU に置く |
| RenderPipeline | `RenderPipeline/FrameConstants.h` | `SDEngine::RenderPipeline::FrameConstants` | ビュー射影と、前フレームのビュー射影・ワールド行列（モーションベクトル用） |
| Asset | `Asset/LitMaterialDesc.h/.cpp` | `SDEngine::Asset::LitMaterialDesc` | Lit マテリアルの CPU 側のデータ（Base Color / Metallic / Smoothness / Normal / Occlusion / Emission。粗さは Smoothness。D-CNV-05） |
| シェーダ | `DepthPrepass.hlsl`、`GBuffer.hlsl`、`DeferredLighting.hlsl` | `VSMain`、`PSMain` | 各パスのシェーダ |
| シェーダ | `Brdf.hlsli` | `DiffuseLambert`、`SpecularGgx`、`VisibilitySmithHeightCorrelated`、`FresnelSchlick` | D-RND-03 の BRDF。マルチスキャッタリング補償と Specular Occlusion の入口は置き、DFG LUT は FR-RND-05 で足す |
| シェーダ | `GBufferEncoding.hlsli` | `EncodeNormalOct24`、`DecodeNormalOct24` | 法線の八面体エンコードを 24bit に詰める（D-RND-02） |
| シェーダ | `LightingStubs.hlsli` | `SampleIblStub` ほか | IBL のスタブ（白、L = 1 の一様な放射輝度）。Shadows / PunctualLights / GI のスタブ |
| テスト | `Tests/Runtime.Tests/RenderPipeline/GBufferEncodingTests.cpp` | — | 八面体エンコードの往復を CPU で確かめる |
| テストシーン | `test_furnace` | — | 白い球を一様な白い環境に置く（[40_検証](../../仕様書/品質/40_検証.md) §3.8） |

- シェーダのファイルの置き場所は、[FR-RHI-02](../01_画面クリアと三角形/FR-RHI-02.md) の確認したいこと 3 で決まる。ここではファイル名だけを書く。
- glTF メッシュの簡易描画（FR-RHI-06）の仮の簡易ライティングは、このパス構成に置き換える。
- 描画データは ECS から取り出したもの（FR-ECS-04）を使い、パスは ECS を直接見ない。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| ホワイトファーネステスト（輝度差 ≤ 2%） | ヘッドレス実行（FR-TST-01）で `test_furnace` を描き、球の画素と背景の画素の平均輝度の差を測る。≤ 2% に入らなければ、値を記録して「実装済み・未検証」に留め、FR-RND-05 のあとで同じテストを判定する | `Build/test-results.txt` の該当行と、測った輝度差 |
| 画像テスト | `test_furnace` の画像を候補と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- glTF メッシュの簡易描画（FR-RHI-06）、bindless とテクスチャ読み込み（FR-RHI-04）
- Render Graph のパス登録（FR-RG-01）、実行順とバリアの自動決定（FR-RG-02）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **Depth の形式とステンシル。** GBuffer の表（D-RND-02）は Depth を `D32_FLOAT` にしているが、Q-TOON-12 は「Deferred Lighting ではステンシルでトゥーンの画素を飛ばす」と決めている。`D32_FLOAT` にはステンシルが無い。おすすめ: Depth を `D32_FLOAT_S8X24_UINT` にし、仕様書の GBuffer の表を先に直す。
2. **GBuffer0 の A の Material Flags のビットの割り当て。** 仕様書に中身が無い。おすすめ: URP の Deferred の Material Flags と同じ割り当てにする（Unity と比べやすい。D-RND-02 の理由と同じ）。
3. **`test_furnace` の球のマテリアル。** 白い球とだけ書かれている。おすすめ: Base Color 白、Metallic 0 と 1、Smoothness 0 / 0.5 / 1 の組み合わせの球を並べ、球ごとに輝度差を記録する。
4. **モーションベクトルの値の定義**（単位と符号）。仕様書は「画面空間の速度」だけ。おすすめ: Unity と同じく、今のフレームの位置 − 前のフレームの位置を UV の単位で書く（TAA とジッタ FR-RND-06 で使う）。

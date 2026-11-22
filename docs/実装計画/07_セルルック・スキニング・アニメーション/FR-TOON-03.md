# FR-TOON-03 トゥーンの描画経路とアルファ

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2）、D-TOON-02、Q-TOON-12、D-RND-01 のパス 1、8、9、D-RG-05（RenderFeature で足したパスもグラフに入る）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

不透明・カットアウト・半透明の画像テスト（D-TST-04 の画像テスト行）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Toon/ToonRenderFeature.h/.cpp` | `SDEngine::RenderPipeline::ToonRenderFeature` | トゥーンのパスを RenderGraph に足す RenderFeature（D-RG-05）。Render Pipeline Asset の Renderer Features の一覧に「Toon (MToon)」として並ぶ（FR-INS-09 の S-10） |
| RenderPipeline | `RenderPipeline/Toon/ToonForwardPass.h/.cpp` | `SDEngine::RenderPipeline::ToonForwardPass` | パス 9。Deferred Lighting の後に、クラスタのライトリストと影を使って Forward+ で MToon を描く（D-TOON-02）。モーションベクトルも同じパスで書く（D-RND-01 のパス表の注） |
| RenderPipeline | `RenderPipeline/Passes/DepthPrepass.cpp`（足す） | — | トゥーンの物体を Depth Prepass に入れ、トゥーンの画素の印をステンシルに書く（Q-TOON-12） |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | ステンシルでトゥーンの画素を飛ばす（Q-TOON-12） |
| RenderPipeline | `RenderPipeline/Toon/ToonAlpha.h/.cpp` | `SDEngine::RenderPipeline::ToonAlphaState` | alphaMode（OPAQUE / MASK / BLEND）と transparentWithZWrite、renderQueueOffsetNumber から、ブレンド、深度の書き込み、描く順を決める |
| シェーダ | `MToon.hlsl`（足す） | — | MASK の alphaCutoff による破棄、BLEND の出力 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ToonAlphaStateTests.cpp` | — | alphaMode と transparentWithZWrite の組み合わせごとの状態を CPU で確かめる |

- ライティングは `ClusteredLighting.hlsli`（FR-RND-03）と `Shadows.hlsli`（FR-RND-04）を共有する。トゥーンは影を受ける（Q-TOON-04）。
- SSAO と SSR をトゥーンに掛けない設定の判定は「GTAO と SSR」（FR-RND-07）で行う。この要件ではステンシルの印を用意するまで。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 不透明の画像テスト | OPAQUE のマテリアルの物体をヘッドレス実行（FR-TST-01）で描き、候補と比べる（D-TST-04 の画像テスト行） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| カットアウトの画像テスト | MASK（alphaCutoff あり）で同じく比べる | 同上 |
| 半透明の画像テスト | BLEND（transparentWithZWrite の有無の 2 通り）で同じく比べる | 同上 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- MToon のシェーディング（FR-TOON-02）
- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03）、影（CSM・シャドウアトラス）（FR-RND-04）
- Render Pipeline Asset の Inspector（FR-INS-09。Renderer Features の一覧）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **ステンシルを持つ深度の形式。** Q-TOON-12 はステンシルを使うと決めているが、GBuffer の表（D-RND-02）の Depth は `D32_FLOAT` でステンシルが無い。Deferred 描画の骨格（[FR-RND-01](../06_PBRライティングと影/FR-RND-01.md)）の確認したいこと 1 と同じ。おすすめ: `D32_FLOAT_S8X24_UINT` にし、仕様書の表を先に直す。
2. **半透明（BLEND）のトゥーンをどのパスで描くか。** パス 9（Toon Forward）は Sky（パス 11）より前にある。深度を書かない半透明の物体をパス 9 で描くと、あとの Sky が背景の画素を上書きし、半透明の物体の後ろが空にならない。おすすめ: OPAQUE と MASK はパス 9 で描き、BLEND は Transparent（パス 13）で、ほかの透明物と一緒に奥から手前へ並べて MToon のシェーダで描く。renderQueueOffsetNumber は透明物の中の順に使う。BLEND の物体は Depth Prepass に入れない（transparentWithZWrite が true のときも同じ）。
3. **画像テストのシーン。** 3 つのアルファの形式を 1 つのシーンに並べるか、`test_toon` を使うか。同梱のモデルに MASK と BLEND のマテリアルがあるかは確かめていない。おすすめ: 平面と球に、alphaMode だけを変えた MToon のマテリアルを付けた専用の配置を `test_toon` の中に用意する。

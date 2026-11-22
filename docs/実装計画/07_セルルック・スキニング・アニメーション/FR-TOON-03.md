# FR-TOON-03 トゥーンの描画経路とアルファ

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2）、D-TOON-02、Q-TOON-12、D-RND-01 のパス 1、8、9、13、D-RND-10（深度 `D32_FLOAT_S8X24_UINT`）、D-RG-05（RenderFeature で足したパスもグラフに入る）、D-ENG-52、D-ENG-59、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

不透明・カットアウト・半透明の画像テスト（D-TST-04 の画像テスト行）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Toon/ToonRenderFeature.h/.cpp` | `SDEngine::RenderPipeline::ToonRenderFeature` | トゥーンのパスを RenderGraph に足す RenderFeature（D-RG-05）。Render Pipeline Asset の Renderer Features の一覧に「Toon (MToon)」として並ぶ（FR-INS-09 の S-10） |
| RenderPipeline | `RenderPipeline/Toon/ToonForwardPass.h/.cpp` | `SDEngine::RenderPipeline::ToonForwardPass` | パス 9。Deferred Lighting の後に、クラスタのライトリストと影を使って Forward+ で OPAQUE と MASK の MToon を描く（D-TOON-02）。モーションベクトルも同じパスで書く（D-RND-01 のパス表の注） |
| RenderPipeline | `RenderPipeline/Passes/TransparentPass.cpp`（足す） | — | パス 13。BLEND の MToon を、ほかの透明物と一緒に奥から手前へ並べ、MToon のシェーダで描く。renderQueueOffsetNumber は透明物の中の順に使う |
| RenderPipeline | `RenderPipeline/Passes/DepthPrepass.cpp`（足す） | — | OPAQUE と MASK のトゥーンの物体を Depth Prepass に入れ、トゥーンの画素の印をステンシル（`D32_FLOAT_S8X24_UINT`。D-RND-10）に書く（Q-TOON-12）。BLEND の物体は入れない（transparentWithZWrite が true のときも同じ） |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | ステンシルでトゥーンの画素を飛ばす（Q-TOON-12） |
| RenderPipeline | `RenderPipeline/Toon/ToonAlpha.h/.cpp` | `SDEngine::RenderPipeline::ToonAlphaState` | alphaMode（OPAQUE / MASK / BLEND）と transparentWithZWrite、renderQueueOffsetNumber から、描くパス（9 か 13）、ブレンド、深度の書き込み、描く順を決める |
| シェーダ | `Runtime/Shaders/MToon.hlsl`（足す） | — | MASK の alphaCutoff による破棄、BLEND の出力 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ToonAlphaStateTests.cpp` | — | alphaMode と transparentWithZWrite の組み合わせごとの状態（描くパス、Depth Prepass に入るか、深度の書き込み、順）を CPU で確かめる |
| テストシーン | `Tests/Scenes/test_toon.scene`（足す） | — | 平面と球に、alphaMode だけを変えた MToon のマテリアル（OPAQUE、MASK、BLEND の transparentWithZWrite の有無）を付けた専用の配置を足す |

- ライティングは `ClusteredLighting.hlsli`（FR-RND-03）と `Shadows.hlsli`（FR-RND-04）を共有する。トゥーンは影を受ける（Q-TOON-04）。
- BLEND をパス 13 で描くのは、パス 9 で描くと、あとの Sky（パス 11）が半透明の物体の後ろの背景を上書きするため。
- SSAO と SSR をトゥーンに掛けない設定の判定は「GTAO と SSR」（FR-RND-07）で行う。この要件ではステンシルの印を用意するまで。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 不透明の画像テスト | `test_toon` の専用の配置の OPAQUE の物体をヘッドレス実行（FR-TST-01）で描き、候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| カットアウトの画像テスト | MASK（alphaCutoff あり）で同じく比べる | 同上 |
| 半透明の画像テスト | BLEND（transparentWithZWrite の有無の 2 通り）で同じく比べる。後ろに空が見えることも画像で確かめる | 同上 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- MToon のシェーディング（FR-TOON-02）
- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03）、影（CSM・シャドウアトラス）（FR-RND-04）
- Render Pipeline Asset の Inspector（FR-INS-09。Renderer Features の一覧）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 深度は `D32_FLOAT_S8X24_UINT` にし、ステンシルでトゥーンの画素を見分ける（D-RND-10 で仕様書は直してある）。
2. OPAQUE と MASK はパス 9（Toon Forward）で描き、BLEND は Transparent（パス 13）で、ほかの透明物と一緒に奥から手前へ並べて MToon のシェーダで描く。renderQueueOffsetNumber は透明物の中の順に使う。BLEND の物体は Depth Prepass に入れない（transparentWithZWrite が true のときも同じ）。
3. 画像テストは、平面と球に alphaMode だけを変えた MToon のマテリアルを付けた専用の配置を `test_toon` の中に用意して描く。

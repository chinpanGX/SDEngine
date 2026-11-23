# FR-TOON-03 トゥーンの描画経路とアルファ

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2）、D-TOON-02、Q-TOON-12、D-RND-01 のパス 1、8、9、13、D-RND-10（深度 `D32_FLOAT_S8X24_UINT`）、D-RG-05（RenderFeature で足したパスもグラフに入る）、D-PH-15（BLEND はパス 13）、D-TST-12、D-ENG-52、D-ENG-59、[coding-style](../../rules/coding-style.md) から作った。名前は「Deferred 描画の骨格」（FR-RND-01）、「クラスタードライトと透明パス」（FR-RND-03）、「Render Pipeline Asset の Inspector」（FR-INS-09）の骨組みに合わせた。

### 受け入れ条件（仕様書のまま）

不透明・カットアウト・半透明の画像テスト（D-TST-04 の画像テスト行）。`test_toon` の中に、平面と球に alphaMode だけを変えた MToon のマテリアルを付けた専用の配置を用意して描く

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Toon/ToonRenderFeature.h/.cpp` | `SDEngine::RenderPipeline::ToonRenderFeature` | トゥーンのパスを RenderGraph に足す RenderFeature（D-RG-05）。自己登録し（D-ENV-09）、Render Pipeline Asset の Renderer Features の一覧に「Toon (MToon)」として並ぶ（FR-INS-09 の S-10）。FR-TOON-02 で `DeferredRenderer` に直接登録した `ToonForwardPass` を、ここからの登録に移す |
| RenderPipeline | `RenderPipeline/Toon/ToonForwardPass.h/.cpp`（FR-TOON-02 の最小の形を広げる） | `SDEngine::RenderPipeline::ToonForwardPass` | パス 9。Deferred Lighting の後に、クラスタのライトリストと影を使って Forward+ で OPAQUE と MASK の MToon を描く（D-TOON-02）。深度は Depth Prepass の値と `EQUAL` で比べ、書かない。モーションベクトルも同じパスで書く（D-RND-01 のパス表の注。形式は FR-RND-01 の Motion Vectors） |
| RenderPipeline | `RenderPipeline/Toon/ToonAlpha.h/.cpp` | `SDEngine::RenderPipeline::ToonAlphaState`、`ResolveToonAlphaState()` | alphaMode（OPAQUE / MASK / BLEND）と transparentWithZWrite、renderQueueOffsetNumber、doubleSided から、描くパス（9 か 13）、Depth Prepass に入るか、ブレンド、深度の書き込み、カリング、透明物の中の順を決める純粋な関数 |
| RenderPipeline | `RenderPipeline/Passes/DepthPrepass.cpp`（足す） | — | OPAQUE と MASK のトゥーンの物体を Depth Prepass に入れ、ステンシルにトゥーンの印（1 ビット）を書く（Q-TOON-12、D-RND-10）。MASK は alphaCutoff で破棄する。BLEND の物体は入れない（transparentWithZWrite が true のときも同じ） |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | ステンシルの印が立った画素を飛ばす（Q-TOON-12） |
| RenderPipeline | `RenderPipeline/Passes/TransparentPass.cpp`（足す） | — | パス 13。BLEND の MToon を、ほかの透明物と一緒に奥から手前へ並べ、MToon のシェーダで描く。並べる順は、まず renderQueueOffsetNumber、同じなら物体の中心のカメラからの距離（奥から）。transparentWithZWrite が true の物体は深度を書く |
| シェーダ | `Runtime/Shaders/MToon.hlsl`（足す） | `PSMain`、`PSMainTransparent` | MASK の alphaCutoff による破棄、BLEND の Premultiplied Alpha の出力（FR-RND-03 の透明物と同じブレンド） |
| シェーダ | `Runtime/Shaders/MToonDepth.hlsl` | `VSMain`、`PSMain` | Depth Prepass に入れるトゥーンの物体の深度とステンシル。MASK は alphaCutoff で破棄する |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ToonAlphaStateTests.cpp` | — | 下のテストコード 1 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ToonStencilTests.cpp` | — | 下のテストコード 2（doctest の GPU のテスト。D-TST-11） |
| テストシーン | `Tests/Scenes/test_toon_alpha.scene`（分け方は FR-TOON-02 の決めたこと 4） | — | 平面と球に、alphaMode だけを変えた MToon のマテリアル（OPAQUE、MASK、BLEND の transparentWithZWrite の有無）を付けた専用の配置（決めたことの 3）。マテリアルは同梱のモデルのものではなく、テスト用の最小の VRM に持つ（決めたこと 4） |

- ライティングは `ClusteredLighting.hlsli`（FR-RND-03）と `Shadows.hlsli`（FR-RND-04）を共有する。トゥーンは影を受ける（Q-TOON-04）。
- BLEND をパス 13 で描くのは、パス 9 で描くと、あとの Sky（パス 11）が半透明の物体の後ろの背景を上書きするため。
- SSAO と SSR をトゥーンに掛けない設定の判定は「GTAO と SSR」（FR-RND-07）で行う。この要件ではステンシルの印を用意するまで。
- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。

### 手順

1. `ResolveToonAlphaState()` のテスト（下の 1）を先に書き、空の関数で失敗を確かめてから作る。
2. `ToonRenderFeature` を作り、FR-TOON-02 の `ToonForwardPass` の登録をここに移す。Render Pipeline Asset の Renderer Features の一覧に「Toon (MToon)」が並ぶことを、FR-INS-09 の UI 自動化のテストの期待に足す（FR-INS-09 の注）。
3. `DepthPrepass` にトゥーンの物体とステンシルの印を足し、`DeferredLightingPass` で印の画素を飛ばす。テスト 2 を通す。
4. `ToonForwardPass` を `EQUAL` の深度比較とモーションベクトルの出力に変える。
5. `TransparentPass` に BLEND の MToon を足す。
6. 専用の配置を作り、ヘッドレス実行で描いて候補を作る（承認待ち）。FR-TOON-02 の `test_toon` の候補が変わらないこと（差が 0）を確かめる（D-TST-12 の (1)）。
7. `RunTests.bat` を回す。

### テストコード

```cpp
// RenderPipeline/ToonAlphaStateTests.cpp（L1。CPU）
TEST_CASE("alpha mode decides the pass, depth prepass, blending and depth write")
{
    using SDEngine::RenderPipeline::ResolveToonAlphaState;
    const auto opaque = ResolveToonAlphaState({.alpha_mode = AlphaMode::Opaque});
    CHECK(opaque.pass == ToonPass::ToonForward);      // パス 9
    CHECK(opaque.in_depth_prepass);
    CHECK_FALSE(opaque.blend);

    const auto mask = ResolveToonAlphaState({.alpha_mode = AlphaMode::Mask, .alpha_cutoff = 0.5f});
    CHECK(mask.pass == ToonPass::ToonForward);
    CHECK(mask.in_depth_prepass);
    CHECK(mask.alpha_test);

    for (const bool z_write : {false, true})
    {
        const auto blend = ResolveToonAlphaState({.alpha_mode = AlphaMode::Blend, .transparent_with_z_write = z_write});
        CHECK(blend.pass == ToonPass::Transparent);   // パス 13
        CHECK_FALSE(blend.in_depth_prepass);           // transparentWithZWrite が true でも入れない
        CHECK(blend.blend);
        CHECK(blend.depth_write == z_write);
    }
}

TEST_CASE("renderQueueOffsetNumber orders BLEND toon objects among transparents before distance")
{
    // 距離が近いがオフセットが大きい物体が、あとに描かれる
}

// RenderPipeline/ToonStencilTests.cpp（doctest の GPU のテスト。D-TST-11）
TEST_CASE("toon pixels are marked in the stencil and skipped by deferred lighting")
{
    // Lit の平面の手前に OPAQUE の MToon の球を置いて Depth Prepass と Deferred Lighting まで描き、
    // 深度ステンシルと Scene Color を読み戻す。球の画素はステンシルの印が 1、Deferred Lighting の出力が書かれていない。
    // BLEND の球では印が 0
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 不透明の画像テスト | `test_toon` の専用の配置の OPAQUE の物体をヘッドレス実行（FR-TST-01）で描き、候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| カットアウトの画像テスト | MASK（alphaCutoff あり）で同じく比べる | 同上 |
| 半透明の画像テスト | BLEND（transparentWithZWrite の有無の 2 通り）で同じく比べる。後ろに空（Sky がまだ無ければクリア色）が見えることも画像で確かめる | 同上 |
| （補助）状態の決め方、ステンシル | テストコードの 1、2（L1） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行 |
| （補助）前の候補を変えない | FR-TOON-02 の `test_toon` の候補との差が 0（D-TST-12 の (1)） | `Build/test-results.txt` の L2 の行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- MToon のシェーディング（FR-TOON-02）
- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03）、影（CSM・シャドウアトラス）（FR-RND-04）
- Render Pipeline Asset の Inspector（FR-INS-09。Renderer Features の一覧）

### 実装で確かめること

- Depth Prepass で書いた深度と、Toon Forward で同じ頂点から求めた深度が一致し、`EQUAL` で欠けないこと。欠けるなら、頂点シェーダの計算を共通にする（`precise` を付ける）。
- Depth Prepass でステンシルを書くとき、PSO のステンシルの設定が D3D12 の Debug Layer の警告を出さないこと。
- Sky（パス 11）がまだ無いので、半透明の後ろはクリア色になる。Sky ができたとき（FR-RND-05）にこの候補が変わるのは D-TST-12 の (2)（仮のものを本物に替える）に当たるかを、そのときに見る。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 深度は `D32_FLOAT_S8X24_UINT` にし、ステンシルでトゥーンの画素を見分ける（D-RND-10 で仕様書は直してある）。
2. OPAQUE と MASK はパス 9（Toon Forward）で描き、BLEND は Transparent（パス 13）で、ほかの透明物と一緒に奥から手前へ並べて MToon のシェーダで描く。renderQueueOffsetNumber は透明物の中の順に使う。BLEND の物体は Depth Prepass に入れない（transparentWithZWrite が true のときも同じ）。
3. 画像テストは、平面と球に alphaMode だけを変えた MToon のマテリアルを付けた専用の配置を `test_toon` の中に用意して描く。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: 専用の配置のマテリアルは、テスト用の最小の VRM（`Tests/Data/Toon/toon_alpha.vrm` と `.meta`。平面と球のメッシュと、alphaMode と transparentWithZWrite だけを変えた MToon のマテリアル 4 つ: OPAQUE、MASK、BLEND、BLEND + transparentWithZWrite）に持ち、VRM の読み込み（FR-TOON-01）の道筋をそのまま使う。VRM は、glTF の JSON を組み立てて GLB に書く生成のスクリプト（`Tools/Make-ToonTestVrm.ps1`）で作り、生成物の `.vrm` と `.meta`（固定の GUID）を Git に入れる。`.mat` で MToon を書けるようにする案は、決定記録に足す決定が要るので採らない。理由: 新しい決定もファイルの形も増やさず、alphaMode の組み合わせを足すときはスクリプトの表に 1 行足すだけで済む。

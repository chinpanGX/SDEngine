# FR-RND-07 GTAO と SSR

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2、§3.1 のパス表（4 Depth Pyramid、5 GTAO、8 Deferred Lighting、9 Toon Forward、12 SSR）、D-RND-01、D-RND-10、Q-TOON-04、Q-TOON-12）、[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注、[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §3.3、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の S-10 の注（Toon: Receive SSAO / SSR）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表と §3.8 の `test_gtao_ssr`、決定記録（D-ENG-52、D-ENG-59、D-TST-09、D-TST-11、D-TST-12）、[coding-style](../../rules/coding-style.md) から作った。名前は 06 の作業の計画（`DeferredRenderer`、`DeferredLightingPass`、`DepthPrepass`、`GBufferTargets`、`DebugViewPass`、`RenderPipelineAsset`、`RenderPipelineAssetDesc::toon_receive_ssao` / `toon_receive_ssr`、`GpuTestContext`）、07 の `ToonForwardPass`（FR-TOON-03 のステンシルの印）、03 の Volume（`VolumeComponent`、`VolumeStack`）、この まとまりの FR-RND-06（`TemporalHistory`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 確定: 画像テスト。
2. トゥーンに SSAO と SSR を掛けない設定（Render Pipeline Asset の「Toon: Receive SSAO」「Toon: Receive SSR」。既定は両方 false。トゥーンの画素は Deferred Lighting で使うステンシルで見分ける。[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注）: GTAO と SSR を有効にしたシーンで、false のとき、トゥーンの画素の AO 係数が 1、SSR の寄与が 0（読み戻して判定）。true のとき、1 でない画素がある。

要件: Hi-Z、GTAO、SSR（Screen Space Ambient Occlusion / Screen Space Reflection オーバーライド）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/ScreenSpace/DepthPyramidPass.h/.cpp` | `AddDepthPyramidPass`、`DepthPyramid` | パス 4（Depth Pyramid（Hi-Z））。Depth Prepass の深度から、mip ごとに 2×2 の最も手前の値（Reverse-Z なので最大。D-CNV-02）を取った HZB（`R32_FLOAT` の mip 付き）をコンピュートで作る。奇数の大きさの端も含める。GTAO か SSR のどちらかが有効なときだけ足す |
| RenderPipeline | `RenderPipeline/ScreenSpace/GtaoPass.h/.cpp` | `AddGtaoPass` | パス 5（GTAO）。Depth と GBuffer2 の法線から、半解像度で GTAO（水平線をスライスごとに探す）の AO を求め、深度を見た双方向のぼかしと全解像度への拡大（`R8_UNORM`）を行う。拡大の段で、「Toon: Receive SSAO」が false なら、ステンシルのトゥーンの印の画素に 1 を書く（受け入れ条件 2 で読み戻すのはこの全解像度の AO） |
| RenderPipeline | `RenderPipeline/ScreenSpace/SsrPass.h/.cpp` | `AddSsrPass` | パス 12（SSR）。GBuffer の法線と Smoothness、HZB でレイを進め、当たった画素の前のフレームの色（`TemporalHistory` の色を、前のフレームの行列で再投影して引く）を鏡面の間接光にする。出力は SSR の色と当たりの確からしさ（`R16G16B16A16_FLOAT`。A が確からしさ）。「Toon: Receive SSR」が false なら、トゥーンの印の画素に 0 を書く（受け入れ条件 2 で読み戻すのはこの出力）。続けて、Scene Color に合成する（合成の式は決めたこと 1） |
| RenderPipeline | `RenderPipeline/ScreenSpace/ScreenSpaceAmbientOcclusion.h/.cpp` | `SDEngine::RenderPipeline::ScreenSpaceAmbientOcclusion` | オーバーライド（`VolumeComponent` の派生。自己登録のマクロで、カテゴリは Lighting。D-VOL-10）。Mode = GTAO（§3.3）。項目、既定値、範囲は URP 6.7 のドキュメントのとおりにし、出典の URL を付ける（D-CNV-06）。URP で Volume のオーバーライドでないもの（URP の SSAO は Renderer Feature）は、名前だけ URP に合わせる。`IsActive()` は強さが 0 より大きいとき |
| RenderPipeline | `RenderPipeline/ScreenSpace/ScreenSpaceReflection.h/.cpp` | `SDEngine::RenderPipeline::ScreenSpaceReflection` | オーバーライド。項目の決め方は Screen Space Ambient Occlusion と同じ。`IsActive()` は URP の SSR と同じ条件 |
| RenderPipeline（足す） | `RenderPipeline/Passes/DeferredLightingPass.cpp`、`Runtime/Shaders/DeferredLighting.hlsl` | — | GTAO の AO を、GBuffer1 の A（マテリアルの Occlusion）と掛けて間接光（SH9 と鏡面の IBL）に効かせる。直接光に効かせる強さは URP の SSAO の「Direct Lighting Strength」に合わせる。GTAO が無いときは AO を 1 とする（内蔵の白のテクスチャを指す） |
| RenderPipeline（足す） | `RenderPipeline/Toon/ToonForwardPass.cpp`、`Runtime/Shaders/MToon.hlsl` | — | 「Toon: Receive SSAO」が true のときだけ、MToon の環境光（`ToonAmbient`）に同じ AO を掛ける。false のときは AO のテクスチャを読まない |
| RenderPipeline（足す） | `RenderPipeline/DeferredRenderer.cpp` | — | パス 4 と 5 を GBuffer のあと、Deferred Lighting の前に、パス 12 を Sky のあと、Transparent の前に登録する（D-RND-01）。`VolumeStack::IsActive<T>()`（FR-VOL-04）が false なら足さない |
| RenderPipeline（足す） | `RenderPipeline/RenderPipelineAsset.h/.cpp` | `GetScreenSpaceToonSettings()` | 「Render Pipeline Asset の Inspector」（FR-INS-09）で作った `toon_receive_ssao`、`toon_receive_ssr` を渡す |
| RenderPipeline（足す） | `RenderPipeline/Passes/DebugViewPass.cpp`、`Runtime/Shaders/DebugView.hlsl` | — | Material のデバッグ表示の Ambient Occlusion（FR-DBG-07）を、GBuffer1 の A と GTAO の AO を掛けた値に変える（FR-DBG-07 の作業の計画の注） |
| シェーダ | `Runtime/Shaders/ScreenSpace/`: `DepthPyramid.hlsl`、`Gtao.hlsl`、`GtaoUpsample.hlsl`、`Ssr.hlsl`、`SsrComposite.hlsl` | `CSMain` | 各パスの式。トゥーンの印は FR-TOON-03 と同じステンシルのビットを読む |
| Tests | `Tests/Runtime.Tests/RenderPipeline/DepthPyramidTests.cpp` | — | 既知の深度（奇数の大きさを含む）から作った HZB の各 mip が、CPU で求めた最大値と一致する（doctest の GPU のテスト） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ToonScreenSpaceTests.cpp` | — | 受け入れ条件 2（AO と SSR の出力を読み戻す。doctest の GPU のテスト。D-TST-11） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ScreenSpacePassSkipTests.cpp` | — | 2 つのオーバーライドの `IsActive()` が false のとき、パス 4、5、12 が Render Graph の出力（FR-RG-06）に無いこと（FR-VOL-04 のテストの形） |
| テストシーン | `Tests/Scenes/test_gtao_ssr.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1、2。滑らかな床（Smoothness 0.9。SSR が映る）、壁と箱の物陰（GTAO が出る）、その前にトゥーンのキャラクター（同梱の VRM。床と壁に近く置き、AO と反射が掛かる位置）、Directional Light、Global Volume（Screen Space Ambient Occlusion と Screen Space Reflection を有効、固定露出）。カメラの Anti-aliasing は None（SSR の前のフレームの色は TAA が無くても要る。決めたこと 2）。細かい中身は 40_検証 §3.8 に書き足す（手順 8） |

- GTAO の Async Compute への振り分けは「Async Compute へのパス振り分け」（FR-RG-08。15 仕上げ）で行う。この要件ではグラフィックスのキューに置く。
- 毎フレームのヒープ確保をしない（NFR-11）。HZB の mip の数は大きさから決め、大きさが変わったフレームだけ作り直す（RenderGraph の一時リソース）。

### 手順

1. `ScreenSpaceAmbientOcclusion` と `ScreenSpaceReflection` のオーバーライドを作る。URP 6.7 のドキュメントから項目、既定値、範囲の一覧を作り、出典の URL をコードのコメントに書く。`ScreenSpacePassSkipTests` を先に書く（下の 3）。
2. `DepthPyramidPass` を作り、`DepthPyramidTests` を通す（下の 1）。
3. `GtaoPass`（半解像度、ぼかし、拡大とトゥーンの印）を作り、Deferred Lighting と Toon Forward に AO を渡す。
4. `SsrPass` と合成を作る。前のフレームの色を `TemporalHistory` から引く。
5. `DeferredRenderer` に登録し、`ToonScreenSpaceTests` を通す（下の 2）。
6. `DebugViewPass` の Ambient Occlusion を GTAO と掛けた値に変える。`test_debug_view` は Volume に 2 つのオーバーライドを持たないので、候補が変わらないことを確かめる（D-TST-12 の (1)）。
7. 前のテストシーンの扱い（D-TST-12 の (1)）: 2 つのオーバーライドは Default Profile に入れない（[13_Volume](../../仕様書/描画/13_Volume.md) §3.2 の Default Profile は Exposure と Tonemapping だけ）ので、前のシーンの候補は変わらない。`RunTests.bat` で確かめる。
8. `test_gtao_ssr.scene` を作って Git に入れ、40_検証 §3.8 の `test_gtao_ssr` の行に中身を書き足す（仕様書の変更。D-PH-15 で決めた「中身は着手時に決め、40_検証 §3.8 に書く」）。ヘッドレス実行で候補を作る（承認待ち）。
9. `Tests\RunTests.bat` を Debug と Release で回す。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/DepthPyramidTests.cpp
TEST_CASE("each HZB mip holds the nearest depth of its 2x2 footprint")
{
    // 37×23（奇数）の既知の深度を GPU に置いて HZB を作り、mip ごとに読み戻して、CPU で求めた max（Reverse-Z）と完全一致する
}

// Tests/Runtime.Tests/RenderPipeline/ToonScreenSpaceTests.cpp（受け入れ条件 2）
TEST_CASE("toon pixels receive no SSAO and no SSR when the asset flags are false")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = MakeGtaoSsrScene();  // test_gtao_ssr と同じ配置。SSAO と SSR を有効
    const auto frame = RenderScreenSpaceFrames(gpu, scene, {.toon_receive_ssao = false, .toon_receive_ssr = false}, 2);  // SSR は前のフレームの色を使うので 2 フレーム
    const std::vector<bool> toon = ReadBackToonStencil(gpu, frame);
    const FloatImage ao = ReadBackAmbientOcclusion(gpu, frame);  // 全解像度の AO
    const FloatImage ssr = ReadBackSsr(gpu, frame);              // SSR の色と確からしさ
    REQUIRE(std::ranges::count(toon, true) > 0);
    uint32_t violations = 0;
    for (const auto& [index, is_toon] : std::views::enumerate(toon))
    {
        if (is_toon && (ao.At(index).x != 1.0f || ssr.At(index) != SDEngine::Float4{0.0f, 0.0f, 0.0f, 0.0f}))
        {
            ++violations;
        }
    }
    CHECK(violations == 0);
    CHECK(gpu.GetDebugMessageCount() == 0);
}

TEST_CASE("toon pixels receive SSAO and SSR when the asset flags are true")
{
    // 同じ配置で 2 つの bool を true にすると、トゥーンの印の画素に AO が 1 でない画素と、SSR の確からしさが 0 でない画素がある
}

// Tests/Runtime.Tests/RenderPipeline/ScreenSpacePassSkipTests.cpp（FR-VOL-04 の形）
TEST_CASE("GTAO, SSR and the depth pyramid are not in the graph when both overrides are inactive")
{
    // 強さ 0 の Profile で 1 フレームを組み立て、"Depth Pyramid"、"GTAO"、"SSR" のパスの名前が Render Graph の出力に無い
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- AO の 1 と SSR の 0 は、シェーダが書く定数なので完全一致で比べる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）で GTAO と SSR を有効にした `test_gtao_ssr` を描き、`--compare <候補>` で比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。SSR は前のフレームの色を使うので、`--frames` は 2 以上の決まった数にする。GPU-Based Validation を有効にする | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| 2. false: トゥーンの AO = 1、SSR = 0 / true: 1 でない画素がある | `ToonScreenSpaceTests`（doctest の GPU のテスト。D-TST-11）: 2 つの bool を false と true で描き、トゥーンの画素（ステンシルで選ぶ）の AO 係数と SSR の寄与を読み戻して判定する | `Build/test-log.txt` の doctest の結果 |
| （関連）パスの省略 | `ScreenSpacePassSkipTests` | 同上 |
| （補助）HZB | `DepthPyramidTests` | 同上 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (1)（切れる）: 2 つのオーバーライドは、前のシーンの Volume に無いので効かない。前のシーンが候補のまま PASS | `Build/test-results.txt` の L2 の行 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、Render Pipeline Asset の Inspector（FR-INS-09。Toon の 2 つの bool）
- トゥーンの描画経路とアルファ（FR-TOON-03。トゥーンの画素のステンシル）、MToon のシェーディング（FR-TOON-02。`ToonAmbient`）
- 大気散乱の空と環境光（FR-RND-05。AO を掛ける間接光と鏡面の IBL）
- Material / Lighting のデバッグ表示（FR-DBG-07。Ambient Occlusion の表示）
- TAA とジッタ（FR-RND-06。前のフレームの色と再投影）
- 無効な効果のパス省略（FR-VOL-04）、ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 実装で確かめること

- URP 6.7 の SSAO と SSR の項目名、既定値、範囲（ドキュメントの URL と取得日をコメントに書く）。URP の SSAO の Method の項目と、GTAO の扱い（§3.3 の Mode = GTAO）を照らし合わせる。
- GTAO の式（スライスの数、ステップの数、半径の扱い）は、元の論文（Jimenez et al. 2016）と URP / HDRP の実装に合わせる。確かめたものをコメントに書く。
- 前のフレームの色はプリエクスポージャ済み（FR-PP-03）なので、前のフレームの露出との比を掛けてから使う（FR-RND-06 の `TemporalHistory` の露出）。
- 法線は GBuffer2（八面体 24bit。FR-RND-01）から読む。トゥーンの画素は GBuffer を書かないので、true のときは深度から復元した法線で求める（決めたこと 3）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Screen Space Ambient Occlusion と Screen Space Reflection の項目、既定値、範囲は、URP 6.7 のドキュメントのとおりにし、出典の URL を付ける（D-CNV-06）。URP で Volume のオーバーライドでないものは、名前だけ URP に合わせる。
- 画像テストのシーンは、床の反射と物陰がある背景にトゥーンのキャラを置いた `test_gtao_ssr` をテストシーンの一覧（FR-TST-04）に足し、受け入れ条件 1、2 で使う。中身は着手時に決め、40_検証 §3.8 に書く（仕様書の変更）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

1. 自己解決（D-PH-31）: パスの順は変えず、SSR の合成のパスで、GBuffer から同じ鏡面の IBL（プリフィルタ済みキューブと Reflection Probe。FR-RND-05）を求め直し、`Scene Color += 確からしさ × (SSR の色 − 鏡面の IBL) × 鏡面の係数（DFG）` にする。鏡面の IBL を求める関数は Deferred Lighting と同じ HLSL の関数（共通のヘッダ）を使う。理由: 鏡面の間接光を二重に数えず、HDRP のように SSR を Lighting の前に移すときも、合成の式を Deferred Lighting に移すだけで済む。
2. 自己解決（D-PH-31）: SSR が有効なときは、Camera の Anti-aliasing によらず前のフレームの色を持つ。TAA が有効なときは TAA の出力（`TemporalHistory`）を使い、None のときは Transparent の前の Scene Color を `TemporalHistory` の色に写すパスを足して次のフレームで使う。履歴が無いフレーム（最初のフレーム、解像度を変えた直後）は SSR の寄与を 0 にする。理由: 履歴の持ち主を `TemporalHistory` の 1 つにまとめたまま、写すパスの有無だけで両方の場合に対応できる。
3. 自己解決（D-PH-31）: 「Toon: Receive SSAO / SSR」が true のとき、トゥーンの印（ステンシル）の画素では、法線を深度から復元して求める（URP の SSAO で法線の元を Depth にしたときと同じ考え方）。SSR の Smoothness は、MToon に無いので固定の値 0.5（URP の Lit の既定）を使い、`ToonScreenSpaceSmoothness` の定数 1 か所に置く。GTAO（パス 5）は Toon Forward（パス 9）より前に走るが、深度は Depth Prepass で書いてあるので、この求め方で足りる。受け入れ条件 2 の「true のとき 1 でない画素がある」は、この求め方で確かめる。理由: パスの順も GBuffer も変えずに済み、MToon に Smoothness の欄を足すときは定数を差し替えるだけで済む。

# FR-GI-02 リファレンス・パストレーサ

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2 とその注）、D-GI-07、D-GI-11（furnace は `test_furnace`、空と太陽を光源にする）、D-TST-04、D-TST-05、D-TST-09、D-TST-11、D-EDT-16（`--path-tracer`、`--spp`、`--seed`）、D-ENG-52、D-RND-03（Lambert）、U-03、[40_検証](../../仕様書/品質/40_検証.md) §3.4、§3.7、§3.8、[coding-style](../../rules/coding-style.md) から作った。SCGI の正解を作るため、SCGI より先に作る（D-GI-07）。DXR の基盤とインスタンスの表は「DXR 基盤とレイクエリ影」（FR-GI-01）、空と SH9 は「大気散乱の空と環境光」（FR-RND-05。`EnvironmentCube`）、`test_furnace` の球の分け方は「Deferred 描画の骨格」（FR-RND-01）の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

1. Cornell Box と Sponza の 4096 spp の正解画像（間接拡散のみ。D-GI-07）を「候補」として保存する（承認は、すべて作り終えたあとにまとめて行う。U-03-4、D-PH-09）。
2. パストレーサ自身の正しさ: [40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_furnace`（白い球を一様な白い環境に置く）で、無限バウンスで描いた球と背景の輝度差 ≤ 2%（D-TST-04 のホワイトファーネスと同じ値。D-GI-11）。
3. 無限に広い平面が一様な空から受ける放射照度は、暫定値（案）「式の値と ±1%」で進める。
4. 乱数の種を変えた 4096 spp の 2 枚の相対平均差は、暫定値（案）「≤ 1%」で進める。

(3)(4) は、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。4096 spp のノイズの大きさは測らないと分からない）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PathTracer/PathTracer.h/.cpp` | `SDEngine::RenderPipeline::PathTracer`、`PathTracerSettings`、`PathTracerMode` | プログレッシブに蓄積するパストレーサ。モードは `All` と `IndirectDiffuse`（決めたこと 6）。目標の spp、1 フレームの spp（決めたこと 5）、乱数の種、最大バウンスを持つ。カメラ、シーン、設定のどれかが変わったら蓄積をやり直す（変わったかは、カメラの行列と `RenderScene` の版の番号で見る）。`IsConverged()` は目標の spp に達したら true |
| RenderPipeline | `RenderPipeline/PathTracer/PathTracerPass.h/.cpp` | `SDEngine::RenderPipeline::PathTracerPass` | RenderGraph のパス（compute、`RayQuery`）。蓄積バッファ（`R32G32B32A32_FLOAT`。A に spp の数）に 1 フレーム分のサンプルを足し、平均を Scene Color に写す。パストレーサで描くときは、GBuffer からライティングまでのパスの代わりに登録する（露出とトーンマップのあとのパスはそのまま） |
| RenderPipeline | `RenderPipeline/PathTracer/PathTracerEnvironment.h` | `PathTracerEnvironment` | 光源の束。シーンのライト（Directional、Point、Spot）、大気散乱の空（FR-RND-05 の `EnvironmentCube` の環境キューブ。太陽の円盤は除く）、太陽の Directional Light（D-GI-11）。テストのために、一様な放射輝度の環境（`Uniform`）にも切り替えられる（決めたこと 7） |
| 共通ヘッダ（C++ と HLSL） | `Runtime/Shaders/PathTracer/PathTracerRandom.h` | `PcgHash()`、`MakeSampleSeed()` | 乱数（PCG のハッシュ。画素、蓄積の番号、`--seed` から種を作る）。C++ のテストで分布を確かめる |
| シェーダ | `Runtime/Shaders/PathTracer/PathTracer.hlsl` | `CSMain` | 経路の追跡。BRDF は Lit の式（D-RND-03 の Lambert と GGX）を `Lit.hlsli`（FR-RND-01）から使い、サンプリングは余弦に比例（拡散）と GGX の可視法線（鏡面）。光源は次の事象の推定（NEE）で直接引き、空は外れたレイで引く。3 回目のバウンスからロシアンルーレットで打ち切る（決めたこと 4）。置き場所は D-ENG-52 |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | — | 起動の引数 `--path-tracer <all または indirect-diffuse>`、`--spp <数>`、`--seed <数>` を足し（D-EDT-16）、ヘッドレス実行で目標の spp に達するまで回して画像を書き出す（`--frames` は使わない。決めたこと 5） |
| Core | `Core/ImageCompare.h/.cpp`（FR-TST-01 で作ったもの。足す） | `ComputeRelativeMeanError()` | 2 枚の float の画像の相対平均差（Σ|a − b| / Σ|b|。チャンネルごとに足す）。FR-GI-04 と FR-DEMO-02 でも使う |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PathTracerTests.cpp` | — | 受け入れ条件 2〜4（値を測る L2 なので doctest の GPU のテスト。D-TST-11） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PathTracerRandomTests.cpp` | — | 乱数の平均と、隣の画素の種が重ならないこと（CPU） |
| テストシーン | `Tests/Scenes/test_cornell_box.scene`、`Tests/Data/Material/CornellBox/*.mat` | — | Cornell Box の配置（決めたこと 8）。SCGI（FR-GI-03、04）と GI デバッグパネル（FR-DBG-11）も使う |
| 画像 | `Tests/Images/test_cornell_box_path_traced.png`、`test_sponza_path_traced.png` | — | 4096 spp、間接拡散のみの正解の候補。`Tests/Images/manifest.json` に `scene` と `args`（`--path-tracer indirect-diffuse --spp 4096 --seed 1`）を持つ項目で登録する（D-TST-09、FR-ANIM-02 の決めたこと 3）。float の正解は `Tests/Images/Reference/<名前>.pfm`（決めたこと 9） |

- Sponza は `Tools/GetSponza.ps1` で `Tests/Data/Sponza/` に取る。無いときは理由を付けて SKIP にする（D-TST-09）。
- 許容値は `Tests/tolerances.json` に `path_tracer_uniform_sky_irradiance`（0.01。暫定）、`path_tracer_seed_difference`（0.01。暫定）を足す。furnace は FR-RND-01 の `white_furnace`（0.02）を使う。

### 手順

1. `PathTracerRandom.h` と `PathTracerRandomTests`（下の 1）を作る。
2. `ComputeRelativeMeanError()` を足し、`ImageCompare` の CPU のテストに 1 件足す。
3. `PathTracer`、`PathTracerPass`、`PathTracer.hlsl` を、まず `All` のモードで、シーンのライトだけで作る。
4. `PathTracerEnvironment` を作り、空と太陽と `Uniform` を光源に足す。
5. `PathTracerTests` の furnace（下の 2）と一様な空（下の 3）を通す。
6. `IndirectDiffuse` のモードを足す。
7. `test_cornell_box.scene` を作り、テストシーンの一覧（FR-TST-04）に足す。
8. 起動の引数を足し、Cornell Box と Sponza の 4096 spp の候補を作ってマニフェストに登録する。
9. 種を変えた 2 枚のテスト（下の 4）を回し、値を記録する。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/PathTracerRandomTests.cpp
TEST_CASE("path tracer random numbers are uniform and do not repeat between neighbouring pixels")
{
    // 256 × 256 の画素 × 64 サンプルの乱数の平均が 0.5 ± 0.001、隣り合う画素の最初の 16 個が一致しない
}

// Tests/Runtime.Tests/RenderPipeline/PathTracerTests.cpp
TEST_CASE("path tracer furnace: every sphere is within 2% of the background")  // 受け入れ条件 2
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = LoadTestScene("test_furnace");
    const FloatImage image = RenderPathTraced(gpu, scene, {.mode = PathTracerMode::All, .spp = 1024, .seed = 1,
                                                           .max_bounces = PathTracerSettings::kUnlimited}, 256, 128);
    const float background = MeanLuminance(image, BackgroundMask(scene));
    for (const auto& [index, sphere] : std::views::enumerate(scene.items))
    {
        const float difference = std::abs(MeanLuminance(image, SphereMask(scene, index)) - background) / background;
        LogInfo("path tracer furnace sphere {}: {:.4f}", index, difference);
        CHECK(difference <= GetTolerance("white_furnace"));  // 0.02
    }
    CHECK(gpu.GetDebugMessageCount() == 0);
}

TEST_CASE("irradiance on a large plane under a uniform sky equals pi times the sky radiance (provisional 1%)")  // 受け入れ条件 3
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = MakeUniformSkyPlaneScene({.plane_half_size = 1000.0f, .sky_radiance = 1.0f});
    const float measured = MeasurePlaneIrradiance(gpu, scene, {.spp = 4096, .seed = 1});  // 中央の点の放射照度
    const float expected = std::numbers::pi_v<float> * 1.0f * PlaneSizeFactor(1000.0f, 0.0f);  // 平面の大きさによる差を式で見積もる
    LogInfo("uniform sky irradiance: measured {:.5f} expected {:.5f}", measured, expected);
    CHECK(std::abs(measured - expected) / expected <= GetTolerance("path_tracer_uniform_sky_irradiance"));  // 0.01（暫定）
}

TEST_CASE("two 4096 spp images with different seeds differ by at most 1% (provisional)")  // 受け入れ条件 4
{
    GpuTestContext gpu;
    const RenderScene scene = LoadTestScene("test_cornell_box");
    const FloatImage first = RenderPathTraced(gpu, scene, {.mode = PathTracerMode::IndirectDiffuse, .spp = 4096, .seed = 1}, 256, 256);
    const FloatImage second = RenderPathTraced(gpu, scene, {.mode = PathTracerMode::IndirectDiffuse, .spp = 4096, .seed = 2}, 256, 256);
    const float difference = SDEngine::ComputeRelativeMeanError(first, second);
    LogInfo("path tracer seed difference: {:.5f}", difference);
    CHECK(difference <= GetTolerance("path_tracer_seed_difference"));  // 0.01（暫定）
}
```

- `PlaneSizeFactor(half_size, height)` は、高さ `height` の点から見た正方形の平面が覆う余弦で重み付けした立体角の割合（平面の外は空の放射輝度ではなく 0 になるとして、式で求める）。測る点は平面の上（高さ 0）なので、平面が自分を遮らない形にする（法線の方向へ 1e-3 m ずらす）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 正解画像を候補として保存 | `Runtime.exe --scene <test_cornell_box または test_sponza> --path-tracer indirect-diffuse --spp 4096 --seed 1` で描き、候補として `manifest.json` に登録する（`approved` は false）。`RunTests.bat` の L2 は、マニフェストの項目の `args` で同じ引数を付けて候補と比べる | 画像と `manifest.json` の行、`Build/test-results.txt` の L2 の行 |
| 2. furnace ±2% | `PathTracerTests`: `test_furnace`（[40_検証](../../仕様書/品質/40_検証.md) §3.8。D-GI-11）を無限バウンスで描き、球と背景の輝度差を求める | `Build/test-results.txt` の該当行と、`Build/test-log.txt` の球ごとの値 |
| 3. 一様な空の下の平面 ±1%（暫定） | 同じテストで、平面の中央で放射照度を測り、式の値（一様な空の放射輝度 × π × 平面の大きさの割合）と比べる | doctest の結果と、記録した値 |
| 4. 種を変えた 2 枚の差 ≤ 1%（暫定） | 同じテストで、種を変えて 4096 spp を 2 回描き、相対平均差を記録する | 同上 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | `Build/test-log.txt` |

### 先に要るもの

- DXR 基盤とレイクエリ影（FR-GI-01。`RaytracingScene`、`RaytracingCommon.hlsli`、`LoadTestScene`）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04。`test_furnace`、`test_sponza`）
- Deferred 描画の骨格（FR-RND-01。Lit の式とマテリアルの読み方）
- 大気散乱の空と環境光（FR-RND-05。空と太陽を光源にする）

### 実装で確かめること

- 4096 spp の Cornell Box（256 × 256 と、候補の 1280 × 720）と Sponza（1920 × 1080）にかかる時間。`RunTests.bat` の L2 に入れて長すぎるとき（1 枚 5 分を超えるとき）は、時間を記録し、L2 の比較だけを残して候補の作り直しを `Tools/` のスクリプトに分ける。
  - 実装では、4096 spp の候補は Cornell Box と Sponza のどちらも 640 × 360 で描いた（Debug、1 フレーム 4 spp で、Cornell Box 全体 9.15 秒、Sponza 全体 37.26 秒）。1 枚 5 分よりずっと短いので、`Tools/` には分けない。
- 1 回のディスパッチの時間が、Windows の GPU のタイムアウト（TDR、2 秒）に近づかないか。近いときは、1 フレームの spp を下げる。
- MToon のマテリアル（トゥーン）を、パストレーサがどう読むか（決めたこと 10）。
- 透明物を、パストレーサが通り抜けるか（D-GI-10。GI の対象外なので、TLAS に入れない FR-GI-01 の形のまま）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. パストレーサで描くときは、Runtime.exe に `--path-tracer <all または indirect-diffuse>`、`--spp <数>`、`--seed <数>` を足して起動する（D-EDT-16 で決定記録に入った）。
2. furnace のシーンは、[40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_furnace` を使う（D-GI-11 と同じ）。一様な環境は、無限に遠い光る球の内側と同じなので、条件の中身を満たす。
3. 「無限に広い平面」は、測る点の高さに比べて十分大きな平面の中央で測り、平面の大きさによる差を式で見積もって記録する。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: 経路は 3 回目のバウンスからロシアンルーレット（続ける確率は経路の重みの最大のチャンネル、上限 0.95）で打ち切り、安全のための最大バウンスは 暫定値 256 にする（`PathTracerSettings::kUnlimited` はこの上限）。furnace の値と一緒に記録する。理由: 偏りを入れずに打ち切れ、上限は定数 1 つで変えられる。
5. 自己解決（D-PH-31）: 1 フレームの spp は 暫定値 4（`--spp 4096` なら 1024 フレーム）。ヘッドレス実行は、`--path-tracer` があるときは `--frames` を見ずに、目標の spp に達するまで回して書き出す。理由: TDR を避けつつ、1 フレームの量は 1 つの定数で変えられる。実装で 16 から 4 に下げた。Sponza の 1920 × 1080 で 16 spp だと、ディスパッチ 1 回が約 1.55 秒で TDR の 2 秒に近いため（4 spp では約 0.27 秒）。
6. 自己解決（D-PH-31）: 「間接拡散のみ」（`IndirectDiffuse`）は、最初に当たった面を Lambert の拡散だけで評価し（鏡面と、その面の Emission と、その面への直接光を除く）、2 回目以降に当たった面からの光（直接光、空、Emission、さらに先のバウンス）をすべて入れたもの、と定める。出力は放射輝度（アルベド / π × 入ってくる間接の放射照度）。理由: SCGI の Resolve の出力にアルベド / π を掛けたもの（FR-GI-04 の決めたこと 2）と同じ量になり、比べる式が 1 つで済む。
7. 自己解決（D-PH-31）: 受け入れ条件 3 のシーンは、ファイルにせずテストの中で作る（`MakeUniformSkyPlaneScene`）。空は `PathTracerEnvironment` の `Uniform`（放射輝度 1）に替える。理由: 大気散乱の空の式に左右されずに π の式と比べられ、`Uniform` は furnace の確認にも使える。
8. 自己解決（D-PH-31）: `test_cornell_box` は、内寸 5.5 m の箱（内蔵の Plane 5 枚。手前は開ける）、左の壁が赤（Base Color 0.63, 0.065, 0.05）、右の壁が緑（0.14, 0.45, 0.091）、ほかは白（0.725, 0.71, 0.68）、中に白い箱を 2 つ（高さ 3.3 m と 1.65 m）、光源は天井の下 0.1 m に真下へ向けた Spot（Spot Angle 120°、強さは 暫定値 2000 lm）、カメラは手前の中央から奥を向く固定のもの。マテリアルは `Tests/Data/Material/CornellBox/` に `.mat` で置く（FR-RND-01 の決めたこと 7 と同じ場所の決め方）。理由: 古典の Cornell Box の色に合わせると色の回り込み（FR-GI-03 の R/G ≥ 1.2）を確かめやすく、光源は今あるライトの種類で作れる。
9. 自己解決（D-PH-31）: 正解は、PNG の候補（L2 の画像比較に使う。出力の 8bit）に加えて、float の値を `Tests/Images/Reference/<名前>.pfm`（Portable Float Map。32bit float の RGB。書き出しと読み込みは `Core/ImageCompare` に数十行で足し、ライブラリを足さない）に保存し、SCGI の比較（FR-GI-04）とデモ v2 の比較（FR-DEMO-02）はこちらを読む。`.pfm` もマニフェストの同じ項目の `reference` の欄から指す。理由: 相対平均誤差は HDR の値で比べる必要があり、PNG の候補の扱い（承認、GOLDEN-STALE）をそのまま使える。
10. 自己解決（D-PH-31）: MToon のマテリアルは、パストレーサでは Base Color（`baseColorFactor` × テクスチャ）の Lambert として扱う（影と陰の色、Rim、アウトラインは使わない）。理由: 間接拡散の正解の目的には十分で、MToon の項を足すときも `PathTracer.hlsl` のマテリアルの読み分けの 1 か所で済む。

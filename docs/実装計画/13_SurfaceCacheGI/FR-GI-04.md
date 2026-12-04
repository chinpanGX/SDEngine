# FR-GI-04 SCGI の Resolve とライティング合成

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2、§3.5）、D-GI-04、D-GI-08 の v2、D-GI-10（透明物には適用しない）、D-RND-01（パス 6、8）、D-RND-06（SH9）、D-TST-04（SCGI の行）、D-TST-11、D-ENG-52、[coding-style](../../rules/coding-style.md) から作った。キャッシュとハッシュの探索は「SCGI のキャッシュ本体」（FR-GI-03）、正解の画像と `ComputeRelativeMeanError()` は「リファレンス・パストレーサ」（FR-GI-02）、再投影のモーションベクトルは「TAA とジッタ」（FR-RND-06）、Deferred Lighting の環境光の束は `EnvironmentLighting`（FR-RND-05）の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

1. パストレーサ（Cornell Box、間接拡散のみ、収束後）との相対平均誤差 ≤ 25%（D-TST-29）。
2. 静止カメラ 60 フレームで、画素ごとの標準偏差の平均（相対）≤ 2%（いずれも D-TST-04）。
3. Quality プリセットごとに、パラメータが §3.5 の表の値になることを CPU テストで確かめる。
4. ライティングへの合成は、GI だけを有効にした画像と、パストレーサの間接拡散のみの画像の相対平均誤差 ≤ 25%（D-TST-04 の SCGI の行を D-TST-29 で置き換えた値）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheQuality.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheQuality`、`SurfaceCacheQualityPreset`、`GetQualityPreset()` | Low / Medium / High / Custom の enum と、§3.5 の表（Size、最小セル、Sample Count、容量、Distance Fallback。最小セルは Size / 256。決めたこと 7）。暫定値で進める。GPU を使わない |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheResolvePass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheResolvePass` | 半解像度の画素ごとに、位置のまわりの 8 つのセル（同じ法線の方向）のパッチを三線形に補間して放射照度を出す（パス 6 の出力。D-RND-01）。パッチが無いセルは重みから外し、全部無いときは SH9 の値を使う |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheATrousPass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheATrousPass` | À-Trous（5 × 5 の B3 スプラインの核、間隔 1、2、4 の 3 回。深度と法線で重みを止める。決めたこと 3） |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheTemporalPass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheTemporalPass` | 時間累積。モーションベクトル（FR-RND-06）で前のフレームの結果を引き、深度と法線が合わないときは捨てる。混ぜる割合は決めたこと 3 |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheUpsamplePass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheUpsamplePass` | 半解像度から全解像度へ、深度と法線で重みを付けた 2 × 2 の補間（joint bilateral）で拡大する。出力は `R16G16B16A16_FLOAT` の間接拡散の放射照度（パス 8 の入力） |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | `DeferredLightingMode::IndirectDiffuseOnly` | 間接拡散の放射照度を入力に足し、アルベド / π を掛けて合成する（パス 8 の入力の GI。D-RND-01）。SCGI が有効なときは、SH9 の拡散の環境光の代わりに使う（決めたこと 4）。「間接拡散の項だけを出す」モードを足す（決めたことの 1）。GI デバッグパネル（FR-DBG-11）の GI Only も同じモードを使う |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheFeature.cpp`（足す） | — | Resolve から Upsample までの 4 つのパスを、Trace のあと、Deferred Lighting の前に登録する。オーバーライドの Quality（FR-GI-05 ができるまでは Medium）から Size、最小セル、Sample Count、容量、Distance Fallback を決める（クリップマップの Size もプリセットの値にする。決めたこと 7） |
| シェーダ | `Runtime/Shaders/SurfaceCache/Resolve.hlsl`、`ATrous.hlsl`、`Temporal.hlsl`、`Upsample.hlsl` | `CSMain` | 上のパスのコンピュート（置き場所は D-ENG-52） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheQualityTests.cpp` | — | 受け入れ条件 3（L1） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheAccuracyTests.cpp` | — | 受け入れ条件 1、2、4。`test_cornell_box` で、パストレーサの正解（FR-GI-02 の決めたこと 9 の float の正解）と比べる。時間安定性は 60 フレームを読み戻して求める（値を測る L2 なので doctest の GPU のテスト。D-TST-11）。相対平均誤差は `ComputeRelativeMeanError()`（FR-GI-02） |
| 画像 | `Tests/Images/test_cornell_box_scgi.png` | — | SCGI を入れた `test_cornell_box` の候補（マニフェストの項目の `scene` は `test_cornell_box`、`args` は `--frames 256`。FR-ANIM-02 の決めたこと 3）。`test_sponza` の候補の作り直しは決めたこと 6 |

- RenderGraph の `AddPass` に渡すパスの名前は `SurfaceCacheResolve`、`SurfaceCacheATrous`、`SurfaceCacheTemporal`、`SurfaceCacheUpsample`（GI の Async Compute 実行（FR-GI-07）のテストが `SurfaceCacheResolve` を引く）。
- 許容値は `Tests/tolerances.json` に `scgi_vs_path_tracer`（0.25。D-TST-29 で 0.15 から変えた）と `scgi_temporal_stability`（0.02）を足す（D-TST-04 の SCGI の行。§3.9 の変更履歴にも書く）。
- 透明物（Transparent）には GI を掛けない（D-GI-10）。

### 手順

1. `SurfaceCacheQuality` と `SurfaceCacheQualityTests`（下の 1）を先に書いて通す。
2. `SurfaceCacheResolvePass` を作り、Resolve の出力だけで受け入れ条件 1（下の 2）を回して値を見る。
3. À-Trous、時間累積、アップサンプルを足し、受け入れ条件 1、2 を通す。
4. Deferred Lighting に合成と「間接拡散の項だけを出す」モードを足し、受け入れ条件 4（下の 4）を通す。
5. `test_cornell_box_scgi` の候補を作り、マニフェストに登録する。前のシーンの候補を確かめる（下の動作検証の D-TST-12 の行）。
6. `test_sponza` の 1080p で、GI の 8 つのパスの GPU 時間（FR-DBG-03 の `--pass-timings`）を測って記録する（NFR-07）。
7. `--count-allocations` で毎フレームのヒープ確保が 0 であることを確かめる。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheQualityTests.cpp
TEST_CASE("quality presets match the table in 15_SurfaceCacheGI section 3.5")  // 受け入れ条件 3
{
    using namespace SDEngine::RenderPipeline;
    struct Expected { SurfaceCacheQuality quality; float size; float min_cell; uint32_t sample_count; uint32_t capacity; bool distance_fallback; };
    const Expected table[] = {
        {SurfaceCacheQuality::Low, 128.0f, 0.5f, 1, 1u << 18, false},
        {SurfaceCacheQuality::Medium, 64.0f, 0.25f, 2, 1u << 18, false},
        {SurfaceCacheQuality::High, 64.0f, 0.25f, 4, 1u << 19, true},
    };
    for (const Expected& expected : table)
    {
        const SurfaceCacheQualityPreset preset = GetQualityPreset(expected.quality);
        CHECK(preset.size == expected.size);
        CHECK(preset.min_cell_size == expected.min_cell);  // = size / 256
        CHECK(preset.sample_count == expected.sample_count);
        CHECK(preset.capacity == expected.capacity);
        CHECK(preset.distance_fallback == expected.distance_fallback);
    }
    CHECK_FALSE(GetQualityPreset(SurfaceCacheQuality::Custom).is_fixed);  // Custom は欄の値を使う（FR-GI-05）
}

// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheAccuracyTests.cpp
TEST_CASE("resolved SCGI matches the path traced indirect diffuse within 25%")  // 受け入れ条件 1
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = LoadTestScene("test_cornell_box");
    const FloatImage reference = LoadReferenceImage("test_cornell_box_path_traced");  // 放射輝度（FR-GI-02 の決めたこと 6）
    const SurfaceCacheFrames frames = RunSurfaceCacheFrames(gpu, scene, {.warm_up_frames = 256, .captured_frames = 1});
    const FloatImage radiance = MultiplyAlbedoOverPi(frames.resolved_irradiance.back(), frames.albedo);  // 決めたことの 2
    const float error = SDEngine::ComputeRelativeMeanError(radiance, reference, GeometryMask(scene));
    LogInfo("scgi vs path tracer: {:.4f}", error);
    CHECK(error <= GetTolerance("scgi_vs_path_tracer"));  // 0.25（D-TST-29）
    CHECK(gpu.GetDebugMessageCount() == 0);
}

TEST_CASE("SCGI is temporally stable with a still camera over 60 frames")  // 受け入れ条件 2
{
    GpuTestContext gpu;
    const RenderScene scene = LoadTestScene("test_cornell_box");
    const SurfaceCacheFrames frames = RunSurfaceCacheFrames(gpu, scene, {.warm_up_frames = 256, .captured_frames = 60});
    const float stability = MeanRelativeStandardDeviation(frames.lit_output);  // 画素ごとの標準偏差 / 平均 の平均
    LogInfo("scgi temporal stability: {:.4f}", stability);
    CHECK(stability <= GetTolerance("scgi_temporal_stability"));  // 0.02
}

TEST_CASE("GI-only lighting matches the path traced indirect diffuse within 25%")  // 受け入れ条件 4
{
    GpuTestContext gpu;
    const RenderScene scene = LoadTestScene("test_cornell_box");
    const FloatImage gi_only = RenderSceneColorAfterFrames(gpu, scene, {.lighting_mode = DeferredLightingMode::IndirectDiffuseOnly}, 257);
    const float error = SDEngine::ComputeRelativeMeanError(gi_only, LoadReferenceImage("test_cornell_box_path_traced"), GeometryMask(scene));
    LogInfo("scgi gi-only vs path tracer: {:.4f}", error);
    CHECK(error <= GetTolerance("scgi_vs_path_tracer"));  // 0.25（D-TST-29）
}
```

- 比べるのは、パストレーサの画像と同じ解像度（256 × 256。FR-GI-02 のテストと同じ）、露出とトーンマップの前の Scene Color。
- `GeometryMask` は空の画素を除く（パストレーサの間接拡散のみの画像では空が 0 なので、どちらでも 0 だが、相対の分母に入れない）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. パストレーサとの相対平均誤差 ≤ 25% | `SurfaceCacheAccuracyTests`: Resolve の出力（放射照度）にアルベド / π を掛けて放射輝度にそろえ、パストレーサの間接拡散のみの正解と比べる（決めたことの 2） | `Build/test-results.txt` の該当行と、`Build/test-log.txt` の値 |
| 2. 時間安定性 ≤ 2% | 同じテストで、静止カメラで 60 フレーム描き、画素ごとの標準偏差の平均（相対）を求める | 同上 |
| 3. Quality プリセットの値 | `SurfaceCacheQualityTests`（L1）: 4 つのプリセットの値を §3.5 の表と比べる | `Build/test-results.txt` の該当行 |
| 4. GI だけの合成画像 ≤ 25% | 同じ GPU のテストで、Deferred Lighting の「間接拡散の項だけを出す」モードの出力を、パストレーサの正解とそのまま比べる | `Build/test-results.txt` の該当行と、`Build/test-log.txt` の値 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | `Build/test-log.txt` |
| （D-TST-12）前のテストシーンの候補画像 | SCGI の RenderFeature を入れていないシーンは変わらない（扱い (1)。FR-GI-03 の動作検証の表）。`test_sponza` は決めたこと 6 | `Build/test-results.txt` の L2 の行 |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

- プリセットの値と見た目は暫定値で、最後の人の確認で決める（§3.5）。

### 先に要るもの

- SCGI のキャッシュ本体（FR-GI-03）、リファレンス・パストレーサ（FR-GI-02。比較の正解）
- Deferred 描画の骨格（FR-RND-01。パス 8）、大気散乱の空と環境光（FR-RND-05。SH9）
- TAA とジッタ（FR-RND-06。モーションベクトルと再投影）

### 実装で確かめること

- 受け入れ条件 1 の誤差がどこに集まるか（箱の角、壁の境目）。誤差の画像を `Build/` に書き出して見る（テストの値は変えない）。
- 256 フレームで収束するか（10 フレームごとの誤差をログに出す）。収束が遅いときは、Warm-up Sample Multiplier（FR-GI-05）の既定を見直す材料として記録する。
- 半解像度の Resolve で、細い物の縁に GI のにじみが出るか（`test_sponza` の柱で見る）。
- GTAO（FR-RND-07）の AO を GI の項に掛けるか（決めたこと 4）で、画面の暗さがどう変わるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件 4 の「GI だけを有効にした画像」は、Deferred Lighting に作る「間接拡散の項だけを出す」モードの出力にする。GI デバッグパネル（FR-DBG-11）の GI Only も同じモードを使う。
2. 受け入れ条件 1 は、Resolve の出力（放射照度）にアルベド / π を掛けてから、パストレーサの間接拡散のみの画像（放射輝度）と比べる。受け入れ条件 4 は合成後の画像どうしなので、そのまま比べる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: Resolve 以降の値は暫定で、À-Trous は 3 回（間隔 1、2、4）、深度の重みは相対の差 1%、法線の重みは内積の 32 乗、時間累積の混ぜる割合は 0.1（履歴が捨てられた画素は 1）。値は `SurfaceCacheResolveSettings` の 1 つの構造体に置き、受け入れ条件 1、2 の値と一緒に記録し、最後の人の確認で決める。理由: 受け入れ条件の 2 つの値（誤差と安定性）が釣り合う所を、構造体の値を変えるだけで探せる。
4. 自己解決（D-PH-31）: SCGI が有効なとき、Deferred Lighting の拡散の環境光（SH9）を SCGI の間接拡散で置き換える（足さない）。鏡面の環境光（プリフィルタ済みキューブ）はそのまま。GTAO の AO は、置き換えたあとの GI の項にも SH9 のときと同じく掛ける。トゥーン（Toon Forward）は、この要件では SH9 の GI Equalization（Q-TOON-04）のままにする。理由: 光を 2 回数えず、トゥーンに SCGI を渡すときも、Toon Forward の環境光の入力を 1 つ替えるだけで済む。
5. 自己解決（D-PH-31）: 「収束後」は、静止カメラで 256 フレーム回したあととする（`warm_up_frames = 256`）。理由: Temporal Smoothing 0.9 の EMA が十分に落ち着くフレーム数で、テストの定数 1 つで変えられる。
6. 自己解決（D-PH-31）: `test_sponza` の Global Volume に SCGI を入れるのは、この要件で行い、`test_sponza` の未承認の候補を作り直して 40_検証 §3.9 の変更履歴に書く（D-TST-12 の (2)。`test_sponza` は「GI を含む総合」の画像なので切らない。D-TST-05）。理由: 総合の画像に GI を入れる時期が 1 つに決まり、以後の要件の候補が GI 込みでそろう。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

7. Quality プリセットに Size を持たせる（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §3.5 の表に Size の列を足した）。Low 128 m、Medium 64 m、High 64 m で、最小セルは Size / 256（Low 0.5 m、Medium と High 0.25 m。§3.5 の最小セルの値と同じ）。Quality が Custom でないときは、クリップマップの Size（FR-GI-03 の決めたこと 5、9 の段の範囲 Size / 2^(3 − 段)）にもプリセットの Size を使う。理由: Size から最小セルと段の範囲が 1 つの式で決まり、Low の最小セル 0.5 m を段の数や式を変えずに表せる（段 0 の範囲 16 m、段 3 は 128 m）。

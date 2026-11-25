# FR-PP-03 Exposure（自動・物理カメラ）

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-01、D-PP-04、§3.2）、[02_規約](../../仕様書/基盤/02_規約.md)（D-CNV-04）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Default Profile の中身）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表（Exposure の行）、[実装で確定すること](../../仕様書/実装で確定すること.md)（自動露出の収束）、D-ENG-59、D-ENG-62、D-TST-11、D-TST-12、[coding-style](../../rules/coding-style.md) から作った。名前は 06〜08 の作業の計画（`RenderPipeline/Exposure.h` の `ComputeEv100` と `ComputeExposureFromEv100`、`Runtime/Shaders/Exposure.hlsli`、`Scene::Camera` の絞り・シャッター速度・ISO、`RenderCamera`、`FrameConstants`、`DeferredLightingPass`、`ToonForwardPass`、`ToonOutlinePass`、`TransparentPass`、`SkyPass`、`GpuTestContext`、`GetTolerance`）と、このまとまりの FR-PP-01（`PostProcessViewState`、`AddPostProcessPasses`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. ヒストグラムの度数が CPU の値と完全一致する。
2. 露出を +1 EV 変えたとき、ライティングの出力が 2 倍になる（相対誤差 ≤ 1e-3。プリエクスポージャ）。
3. 「明るいシーンと暗いシーンで、読み戻した EV が期待値に収束する」は、暫定値（案）「輝度が一様なシーンで、60 フレーム後の EV が、CPU でヒストグラムから求めた期待値と ±0.1 EV 以内（Adaptation Speed は既定値）」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。
4. 自動露出が昼と夜の明るさの差に追従する（FR-TOD-05）も、同じ値を使う。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/Exposure.h/.cpp` | `SDEngine::RenderPipeline::Exposure`、`ExposureMode` | 拡張のオーバーライド（D-PP-04。Add Override のカテゴリは Exposure。D-VOL-10）。§3.2 の Mode、Fixed EV100、Compensation、Limit Min / Max、Adaptation Speed、Histogram Percentages と、HDRP の Exposure のドキュメントにあるほかの項目（出典の URL を付ける）。Mode の値と動かす項目の範囲は決めたこと 5、3。`IsActive()` は HDRP に合わせる |
| RenderPipeline | `RenderPipeline/Exposure.h/.cpp`（足す） | `ComputeHistogramBin(luminance, ev_min, ev_max)`、`ComputeTargetEv(std::span<const uint32_t> histogram, const ExposureSettings&)`、`AdaptEv(current, target, speed, delta_seconds)` | FR-RND-02 の EV100 の式の隣に、ヒストグラムのビンの求め方、Histogram Percentages の範囲の平均からの目標の EV、Limit と Compensation、近づけ方（HDRP の式）を置く。HLSL と同じ順で計算する（テストの期待値もこの関数で出す） |
| RenderPipeline | `RenderPipeline/PostProcess/ExposureState.h/.cpp` | `SDEngine::RenderPipeline::ExposureState` | ビューごとの露出の GPU のバッファ（今の EV、プリエクスポージャの係数、前のフレームの係数）と、128 ビンのヒストグラムのバッファ。`PostProcessViewState`（FR-PP-01）に持たせる。テストと Rendering Debugger（このあとの FR-DBG-10）が読み戻す。最初のフレームの値は「実装で確かめること」 |
| RenderPipeline | `RenderPipeline/PostProcess/ExposurePasses.h/.cpp` | `AddExposureHistogramPass()`、`AddExposureAdaptPass()` | D-PP-01 の先頭の「Exposure（自動露出の計測）」。Scene Color（プリエクスポージャで割り戻した値）の輝度のヒストグラム（HDRP と同じ 128 ビン。EV の範囲は HDRP の既定）をコンピュートで作り、目標の EV を求めて近づけ、`ExposureState` に書く。Fixed と Physical Camera ではヒストグラムを作らず、EV を直接書く。`PostProcessPass` の Exposure のスタブを替える |
| RenderPipeline | `RenderPipeline/FrameConstants.h`（足す） | `FrameConstants::exposure_buffer_index` | ライティングのシェーダが前のフレームの露出（プリエクスポージャの係数）を bindless で読むための番号 |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`、`RenderPipeline/Toon/ToonForwardPass.cpp`、`ToonOutlinePass.cpp`、`RenderPipeline/Passes/TransparentPass.cpp`、`RenderPipeline/Sky/SkyPass.cpp`（変える） | — | プリエクスポージャ: ライティングの出力（Emission を含む）に、前のフレームで求めた露出を掛ける（HDRP と同じ。D-PP-04、D-CNV-04）。シェーダの変更は `Exposure.hlsli` の関数を呼ぶだけにする。MToon（`ToonForwardPass`、`ToonOutlinePass`）は、光に掛ける露出を `GetPreExposure()` に替え、`ToonExposureCompensate()`（FR-TOON-02 の決めたこと 5）を割らない形にする（決めたこと 11） |
| RenderPipeline | `RenderPipeline/PostProcess/UberPass.cpp`（変える） | — | FR-PP-01 で Uber に置いた暫定の露出（FR-PP-01 の決めたこと 4 の `ApplyTemporaryExposure()`）を外す |
| RenderPipeline | Default Profile のファイル（変える） | — | Exposure を足す（[13_Volume](../../仕様書/描画/13_Volume.md) §3.2）。中身は決めたこと 8 |
| シェーダ | `Runtime/Shaders/Exposure.hlsli`（足す） | `GetPreExposure()`、`ComputeHistogramBin`、`ComputeTargetEv`、`AdaptEv` | CPU と同じ式 |
| シェーダ | `Runtime/Shaders/PostProcess/ExposureHistogram.hlsl`、`ExposureAdapt.hlsl` | `CSMain` | ヒストグラム（グループ共有メモリで数えてから `InterlockedAdd` で足す）と、目標の EV と近づけ |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ExposureHistogramTests.cpp` | — | 受け入れ条件 1 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PreExposureTests.cpp` | — | 受け入れ条件 2 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/AutoExposureTests.cpp` | — | 受け入れ条件 3、4 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ExposureTests.cpp`（足す） | — | `ComputeTargetEv`、`AdaptEv` の CPU の既知の値 |
| テストシーン | `Tests/Scenes/test_pp_exposure.scene`、`.volumeprofile`（D-TST-09、D-ENG-59） | — | 輝度が一様なシーン（光らない白い面がカメラの視野を埋め、Directional Light 1 つ）。Global Volume に Automatic Histogram の Exposure。テストは同じ配置の `RenderScene` を C++ で組む（FR-RND-01 の `FurnaceTests` と同じ形） |
| テスト | `Tests/tolerances.json`（足す） | `auto_exposure_convergence`（`frames: 60`、`ev: 0.1`）、`exposure_histogram`（0）、`pre_exposure_ratio`（1e-3） | 受け入れ条件 3 と 4 の値を 1 つの項目に置く。FR-TOD-05 も同じ項目を読む |

- プリエクスポージャには、前のフレームで求めた露出を使う（HDRP と同じ。決めたこと）。ヒストグラムは、プリエクスポージャで割り戻した値で数える。
- ヒストグラムの度数は整数で数える（`uint`）。重みを付ける計測（Metering Mode）でも、重みを整数にして足し、CPU も同じ整数で数える（完全一致のため）。
- 毎フレームのヒープ確保をしない（NFR-11、D-ENG-37）。`ExposureState` のバッファは、ビューを作るときに 1 回作る。

### 手順

1. HDRP の Exposure のドキュメントから項目と既定値の一覧を作り、出典を書く。HDRP のソースでヒストグラムの範囲、ビンの求め方、目標の EV、近づけの式、最初のフレームの扱いを確かめる。
2. `Exposure` のオーバーライドを作り、自己登録のマクロで登録する（カテゴリは Exposure）。型情報と C# の生成物を作り直す。
3. `Exposure.h` に CPU の式を足し、`ExposureTests` の既知の値を通す（下の 1）。テストを先に書く。
4. `ExposureState`、`ExposureHistogram.hlsl`、`AddExposureHistogramPass` を作り、`ExposureHistogramTests` を通す（下の 2）。
5. `ExposureAdapt.hlsl`、`AddExposureAdaptPass` を作る。Fixed と Physical Camera の EV の書き方を作る（Physical Camera は決めたこと 7）。
6. `FrameConstants` と `Exposure.hlsli` の `GetPreExposure()` を足し、ライティングのパスでプリエクスポージャを掛ける。Uber の暫定の露出を外す。`PreExposureTests` を通す（下の 3）。
7. `AutoExposureTests` を通し（下の 4）、測った EV の差を `Build/test-log.txt` に書く。値を [実装で確定すること](../../仕様書/実装で確定すること.md) への記録として報告する（仕様書への記録は進める役。D-PH-21）。
8. Default Profile に Exposure を足す。前のテストシーンの候補画像が変わるときは D-TST-12 のとおりに扱う。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/ExposureHistogramTests.cpp（受け入れ条件 1）
TEST_CASE("the exposure histogram on the GPU has exactly the CPU counts")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const FloatImage input = MakeLuminanceRampImage(256, 128);  // EV の範囲の外も含む輝度の段階
    const std::array<uint32_t, 128> gpu_counts = RunExposureHistogramAndReadBack(gpu, input);
    std::array<uint32_t, 128> cpu_counts = {};
    for (const SDEngine::Float4& texel : input.texels)
    {
        ++cpu_counts[ComputeHistogramBin(Luminance(texel), HISTOGRAM_EV_MIN, HISTOGRAM_EV_MAX)];
    }
    CHECK(gpu_counts == cpu_counts);
    CHECK(gpu.GetDebugMessageCount() == 0);
}

// Tests/Runtime.Tests/RenderPipeline/PreExposureTests.cpp（受け入れ条件 2）
TEST_CASE("one more EV of exposure doubles the pre-exposed lighting output")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = MakeUniformLuminanceScene();
    const FloatImage base = RenderSceneColorAfterFrames(gpu, scene, MakeFixedExposureProfile({.compensation = 0.0f}), 2);
    const FloatImage brighter = RenderSceneColorAfterFrames(gpu, scene, MakeFixedExposureProfile({.compensation = 1.0f}), 2);
    const double ratio = MeanLuminance(brighter) / MeanLuminance(base);  // 2 フレーム目は前のフレームの露出が落ち着いている
    LogInfo("pre-exposure ratio: {:.6f}", ratio);
    CHECK(std::abs(ratio - 2.0) / 2.0 <= GetTolerance("pre_exposure_ratio"));  // 1e-3
}

// Tests/Runtime.Tests/RenderPipeline/AutoExposureTests.cpp（受け入れ条件 3、4）
TEST_CASE("automatic histogram exposure converges to the CPU target within the shared tolerance")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const AutoExposureTolerance tolerance = GetAutoExposureTolerance("auto_exposure_convergence");  // 60 フレーム、0.1 EV
    const AutoExposureResult result = RunAutoExposureFrames(gpu, MakeUniformLuminanceScene(), tolerance.frames);
    const float expected_ev = ComputeTargetEv(result.cpu_histogram, result.settings);  // 最後のフレームの Scene Color から CPU で数えた度数
    LogInfo("auto exposure: gpu {:.4f} EV, expected {:.4f} EV", result.gpu_ev, expected_ev);
    CHECK(std::abs(result.gpu_ev - expected_ev) <= tolerance.ev);
}
```

- `MakeUniformLuminanceScene`、`RunAutoExposureFrames`、`RenderSceneColorAfterFrames` は `Tests/Runtime.Tests/Common/` に置き、FR-TOD-05 も使う。フレームの経過時間は決めたこと 9。
- 受け入れ条件 2 の「+1 EV」の向きは決めたこと 4（Compensation +1）。上のコードはその形で書いた。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ヒストグラムの度数が完全一致 | `ExposureHistogramTests`（doctest の GPU のテスト。D-TST-11） | `Build/test-log.txt` の doctest の結果 |
| 2. +1 EV で 2 倍（≤ 1e-3） | `PreExposureTests`: 露出だけを +1 EV 変えて描き、露出が落ち着いてから Scene Color（ライティングの出力）を読み戻して比べる | `Build/test-log.txt` の比の値と doctest の結果 |
| 3. 60 フレーム後の EV ±0.1（暫定） | `AutoExposureTests`（D-TST-11）で輝度が一様なシーンを 60 フレーム描き、読み戻した EV と、CPU でヒストグラムから求めた期待値を比べ、差を記録する | `Build/test-log.txt` の測定値。[実装で確定すること](../../仕様書/実装で確定すること.md) への記録 |
| 4. 昼夜の追従も同じ値を使う | 3 の値（60 フレーム、±0.1 EV）を `Tests/tolerances.json` の 1 つの項目（`auto_exposure_convergence`）に置き、`AutoExposureTests` がその項目を読むことを、この要件の番で確かめる。すぐ後ろの「昼夜の明るさへの自動露出の追従」（FR-TOD-05）のテストも同じ項目を読む。追従そのものの判定は FR-TOD-05 の受け入れ条件（D-PH-14） | `Build/test-log.txt`、`Tests/tolerances.json` |
| （D-TST-12）前のテストシーンの候補画像 | Default Profile に Exposure を足し、プリエクスポージャを入れるので、06〜09 のテストシーンの候補で差が出たものは、未承認のものに限って作り直し、変更履歴（40_検証 §3.9）に要件 ID、シーン名、理由を書く | 変更履歴の行、`Tests/Images/manifest.json` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、無効な効果のパス省略（FR-VOL-04）
- 固定露出と暫定トーンマップ（FR-RND-02）、Deferred 描画の骨格（FR-RND-01）、MToon のシェーディング（FR-TOON-02）、大気散乱の空と環境光（FR-RND-05）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、許容値と golden の変更履歴（FR-TST-05）

### 実装で確かめること

- HDRP のヒストグラムの EV の範囲（Limit から求めるか、固定か）と、範囲の外の画素の数え方（端のビンに入れるか、捨てるか）。CPU の `ComputeHistogramBin` を同じにする。
- 最初のフレーム（前のフレームの露出が無い）のプリエクスポージャの値。HDRP の初期化（リセット時の露出）に合わせる。60 フレームの収束は、この初期値から測る。
- 環境キューブ、Reflection Probe のキャプチャ（FR-RND-05）にプリエクスポージャを掛けるか。HDRP と同じく、キャプチャは掛けない値で持ち、使う側で掛ける形かを確かめる。
- MToon（FR-TOON-02）のシェーディングの定数（影の色など）が、プリエクスポージャを掛けたあとも MToon の参照（`MToonReference`）と比べたテストを通るか（MToon の露出の扱いは決めたこと 11）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Exposure の項目は §3.2 の主なパラメータの名前を使い、ほかの項目と既定値は HDRP の Exposure のドキュメントに合わせ、出典の URL を付ける。
2. ヒストグラムは HDRP と同じ 128 ビン。EV の範囲は HDRP の既定に合わせる。
3. プリエクスポージャには、前のフレームで求めた露出を使う（HDRP と同じ）。受け入れ条件 2 は、露出が落ち着いてから測る。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: 受け入れ条件 2 の「+1 EV」は、Compensation を +1 したとき（Fixed で Fixed EV100 を −1 したときと同じ）と読み、そのとき Scene Color が 2 倍になることを確かめる。理由: Unity と HDRP の Compensation の向き（+ で明るく）にそろい、テストのコードを変えずに済む。
5. 決まっていた（根拠: D-ENG-62 (1) は enum の整数を宣言の順に 0 から振ると決め、D-PP-04 の並びは Fixed / Automatic Histogram / Physical Camera）: `ExposureMode` は Fixed 0、Automatic Histogram 1、Physical Camera 2 と C++ で値を明示して宣言する。HDRP の番号は使わない。
6. 自己解決（D-PH-31）: 項目と既定値は HDRP の Exposure のものをすべて持つ。動きを作るのは Metering Mode の Average、Spot、Center Weighted だけにし、Mask、Procedural、Luminance Source、Curve Remapping は値を持つだけで、選ばれたら `LogWarning` で「未実装」を 1 回出す（FR-PP-01 の AgX と同じ扱い）。理由: ファイルの形が HDRP とそろい、動きを足すときもファイルと Inspector を変えずに済む。
7. 自己解決（D-PH-31）: 絞り・シャッター速度・ISO は、HDRP と同じく Camera に残し（Camera のファイルと Inspector は変えない）、Exposure の Physical Camera モードがメインの描くカメラの値を読む。FR-RND-02 の決めたこと 1 の「移す」は、使い方を移すと読む。理由: Unity のシーンの Camera の値をそのまま写せ、カメラごとに露出を変えられる形のまま残る。
8. 自己解決（D-PH-31）: Default Profile の Exposure の Mode は Physical Camera にする（ほかの値は HDRP の既定）。理由: 固定露出と暫定トーンマップ（FR-RND-02）の Camera の値の明るさのままで、前のテストシーンの候補をできるだけ変えない（D-TST-12）。値は 13_Volume §3.2 の中身の決まりの中で選べ、最後の人の確認で変えるときもファイル 1 つで済む。
9. 自己解決（D-PH-31）: 自動露出の近づけに使う経過時間は、テストとヘッドレス実行ではコマ送り（FR-TIME-01）と同じ固定の `STEP_DELTA_SECONDS`（1/60 秒。`--fixed-delta` があればその値。FR-ANIM-03 の決めたこと 3）、エディタとの接続中は実際の経過時間に Time Scale を掛けたもの（FR-TIME-03）を使う。経過時間は `Time` の 1 つの値から読み、Exposure は経過時間の出どころを知らない。理由: 60 フレーム後の EV が実行ごとに同じになり、出どころを替えるときも `Time` の側だけで済む。
10. 自己解決（D-PH-31）: HDRP と同じく Speed Dark to Light、Speed Light to Dark の 2 つと Adaptation Mode を持ち、§3.2 の「Adaptation Speed」は 2 つの総称と読む。受け入れ条件 3 は、2 つとも HDRP の既定値で測る。理由: HDRP のシーンの値を写せ、§3.2 の 1 つの名前とも食い違わない。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

11. MToon の `ToonExposureCompensate()`（FR-TOON-02 の決めたこと 5）は、この要件のあと、Lit と同じプリエクスポージャの係数 `GetPreExposure()`（前のフレームで求めた露出）を使う。MToon は光の色と強さに `GetPreExposure()` を掛けて色を求め、Scene Color にそのまま書く。Tonemap（Uber）が露出を掛けなくなるので、`ToonExposureCompensate()` は割らずにそのまま返す形にする（関数は残す）。Emission と MatCap は露出を掛けずに書く（FR-TOON-02 の前と同じ見え方）。`test_toon_*` の候補は、Default Profile の Physical Camera（決めたこと 8）で前と同じ露出になるので変わらないことを確かめ、変わるときは D-TST-12 で扱う。FR-TOON-02 の決めたこと 6 に同じ内容を書いた。理由: 露出の出どころを Lit と 1 つにそろえ、露出が 2 回掛かることも 0 回になることもない。
12. 実装での名前（補足）: 露出のスタブは `MakeExposureSettings`（`ExposureState.h`）と `AddExposurePasses`、`AddExposurePreparePass` になった。経過時間は `RenderScene::delta_seconds` から `PostProcessViewState::delta_seconds` に渡す。

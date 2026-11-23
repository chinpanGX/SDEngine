# FR-RND-08 アップスケーラの選択

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、D-RND-08、Q-RND-03、D-RND-01（パス 14）、D-GI-11、D-ENG-52、D-ENG-57、D-ENG-60、D-ENG-62、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の S-10 とその注（Upscaler Priority はこの要件で足す）、[40_検証](../../仕様書/品質/40_検証.md) §2 の注（FLIP）、§3.4、§3.5、§3.7、[実装で確定すること](../../仕様書/実装で確定すること.md)、[libraries](../../rules/libraries.md)、[coding-style](../../rules/coding-style.md) から作った。TAA は「TAA とジッタ」（FR-RND-06）の `TemporalHistory`、`AddTemporalAntiAliasingPass`、`GetHaltonJitter`、`ApplyJitter` を広げる。Render Pipeline Asset は「Render Pipeline Asset の Inspector」（FR-INS-09）の `Asset::RenderPipelineAssetDesc`（Render Scale を既に持つ）と `RenderPipeline::RenderPipelineAsset` に足す。2 つの設定の比較と時間の比は、「Enhanced Barriers への切替」（FR-RG-07）の `--compare-variants`、`--pass-timings`（FR-DBG-03 で作ったもの）、`Tools/Test-FrameTimeRatio.ps1` を使う。

### 受け入れ条件（仕様書のまま）

確定: 画像テスト。優先順位リストの選択は、環境ごとの選択結果の表の CPU テストで判定する。FSR / DLSS / XeSS は、使える環境（SDK を入手でき、ライセンス上同梱でき、GPU が対応する）でだけ判定し、使えなければ SKIP とする。SKIP は合格に数えない（その方式は「実装済み・未検証」）。ライセンスを確かめた結果は、最後の人の確認で報告する（Q-RND-03）。画質と性能は、暫定値（案）「内部解像度 720p から 1080p へのアップスケール画像と、ネイティブ 1080p の画像の FLIP の平均 ≤ 0.1。アップスケールの GPU 時間がネイティブ 1080p の 70% 以下」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Upscale/UpscalerKind.h` | `SDEngine::RenderPipeline::UpscalerKind` | `TemporalAntiAliasingUpscale = 0`、`Fsr = 1`、`Dlss = 2`、`Xess = 3`（値を明示し、足すときは後ろ。D-ENG-62 (1)） |
| RenderPipeline | `RenderPipeline/Upscale/IUpscaler.h` | `SDEngine::RenderPipeline::IUpscaler`、`UpscaleInputs` | 共通の口。`AddUpscalePass(RenderGraph&, const UpscaleInputs&)`（内部解像度の色、深度、モーションベクトル、ジッタ、露出、出力解像度）と `IsAvailable()`、`GetDisplayName()`。出力は出力解像度の色のハンドル |
| RenderPipeline | `RenderPipeline/Upscale/TaauUpscaler.h/.cpp` | `SDEngine::RenderPipeline::TaauUpscaler` | 自前の TAAU。FR-RND-06 の TAA を、出力解像度で履歴（`TemporalHistory`）を持ち、内部解像度の色を出力の画素へ引き伸ばして混ぜる形に広げる（パス 14）。近傍クリップと履歴の引き方は `TemporalAA.hlsli` の関数を共有する。SDK を待たずに先に作る（決めたことの 1） |
| RenderPipeline | `RenderPipeline/Upscale/FsrUpscaler.h/.cpp`、`DlssUpscaler.h/.cpp`、`XessUpscaler.h/.cpp` | `FsrUpscaler`、`DlssUpscaler`、`XessUpscaler` | 各 SDK のラッパ。ライセンスを調べて同梱できると判断したものだけ作る（決めたことの 1、5）。作らない方式は `IsAvailable()` が false の空の実装を置き、選択の表から外れる |
| RenderPipeline | `RenderPipeline/Upscale/UpscalerSelector.h/.cpp` | `SDEngine::RenderPipeline::SelectUpscaler(std::span<const UpscalerKind> priority, const UpscalerEnvironment&)`、`UpscalerEnvironment` | 優先順位の並びを先頭から見て、使える最初の方式を返す。環境（SDK の有無、GPU のベンダーと対応、OS）は引数の構造体で与え、CPU テストで表と比べる。どれも使えなければ `TemporalAntiAliasingUpscale`（いつも使える） |
| RenderPipeline | `RenderPipeline/Upscale/UpscaleSettings.h/.cpp` | `ComputeInternalResolution(output, render_scale)`、`IsUpscaling()` | Render Scale から内部解像度を求める（各辺を丸めて 2 の倍数。最小 0.5、最大 1.0）。Render Scale が 1.0 のときはアップスケーラを使わず、FR-RND-06 の TAA のまま（決めたこと 6） |
| RenderPipeline | `RenderPipeline/DeferredRenderer.cpp`（変える） | — | `IsUpscaling()` のとき、GBuffer から TAA の手前までを内部解像度で描き、パス 14 を選んだアップスケーラにする。カメラの Anti-aliasing が None でも、アップスケールのときはジッタを入れる（決めたこと 6）。パス 15 以降（ポストプロセス）は出力解像度 |
| RenderPipeline | `RenderPipeline/RenderPipelineAsset.h/.cpp`（変える） | `GetUpscaleSettings()` | Render Scale と Upscaler Priority を渡す |
| Asset | `Asset/RenderPipelineAssetDesc.h`、`RenderPipelineAssetLoader.cpp`（足す） | `upscaler_priority` | `.renderpipeline` の `upscalerPriority`（整数の並び。D-ENG-61 (1)）。無いときの既定は決めたこと 4 の並び |
| Core | `Core/ImageCompare.h/.cpp`（足す） | `ComputeFlipMean()` | NVIDIA FLIP（LDR）の平均を返す（D-GI-11。決めたことの 2）。`Runtime.exe --compare` と `--compare-variants` の結果にも FLIP の平均を書く。FLIP は [libraries](../../rules/libraries.md) の手順で `External/flip`（git submodule）に足し、`src/cpp/FLIP.h` を使う（決めたこと 8） |
| Editor.Core / Editor | Render Pipeline Asset の Inspector（FR-INS-09 で作ったもの。足す） | — | S-10 の Quality に Upscaler Priority の行（並びの編集。上下に動かすボタン。Unity の Upscaler Priority List と同じ見せ方）。変更は `DocPatch`（FR-INS-09 と同じ送り方） |
| シェーダ | `Runtime/Shaders/Upscale/Taau.hlsl` | `CSMain` | TAAU のコンピュート（置き場所は D-ENG-52） |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`（デモ v1 FR-DEMO-01 で作ったもの。足す）、`main.cpp` | — | `--upscaler <taau\|fsr\|dlss\|xess>`（優先順位を無視してその方式に固定。使えなければ終了コード 5）と `--render-scale <値>` を足し、`--compare-variants` の設定として `render-scale` を登録する。`--compare-variants` に、判定に使う許容値の行を選ぶ `--variant-tolerance <行の名前>`（既定は画像テストの行）を足す。名前は作るときに [40_検証](../../仕様書/品質/40_検証.md) の起動の引数の注に足す |
| テスト | `Tests/Runtime.Tests/RenderPipeline/UpscalerSelectorTests.cpp` | — | 環境ごとの選択結果の表の CPU テスト |
| テスト | `Tests/Runtime.Tests/RenderPipeline/UpscaleSettingsTests.cpp` | — | 内部解像度の丸めと、Render Scale 1.0 で使わないこと |
| テスト | `Tests/Runtime.Tests/Core/ImageCompareTests.cpp`（足す） | — | FLIP の平均が、FLIP の公式のテストの値と 1e-4 以内で一致する。画像は FLIP のリポジトリの 2 枚（`External/flip/images/reference.png`、`test.png`）をそのまま読み、値は `Tests/Data/Flip/expected.json` から読む（作り方は決めたこと 8） |
| テスト | `Tests/Editor.Tests/Inspector/RenderPipelineAssetUpscalerTests.cs` | — | Upscaler Priority の行の並べ替えが Undo でき、YAML の `upscalerPriority` に保存されて読み戻せる |
| テスト | `Tests/Images/manifest.json`、`Tests/RunTests.bat`（変える） | — | 方式ごとの画像テストの項目 `test_upscale_<taau\|fsr\|dlss\|xess>`（`scene` は `test_taa`、`args` は `--resolution 1920x1080 --render-scale 0.6666667 --upscaler <方式>`。FR-ANIM-02 の決めたこと 3 の形）。L2 に方式ごとの 2 行: `L2 upscale-flip-<方式>`（`--compare-variants render-scale=1,0.6666667 --upscaler <方式> --variant-tolerance upscaler_flip_mean`）と `L2 upscale-time-<方式>`（`--frames 720 --pass-timings Build/perf/upscale_<方式>.json` と `Test-FrameTimeRatio.ps1 -Tolerance upscaler_frame_time_ratio`） |

- 外部の SDK と FLIP を足すときは [libraries](../../rules/libraries.md) の手順に従う（版、使い道、ライセンス、導入日を一覧に書く）。
- `Tests/tolerances.json` に `upscaler_flip_mean`（暫定 0.1）と `upscaler_frame_time_ratio`（暫定 0.7）を足し、40_検証 §3.9 の変更履歴に書く（FR-TST-05）。

### 手順

1. ライセンスを調べる（決めたことの 1、5）。結果を、まとまりの表の補足と [99_人の確認](../99_人の確認.md) に報告として書く。同梱すると判断した SDK だけ、[libraries](../../rules/libraries.md) の手順で足す。
2. `UpscalerKind`、`SelectUpscaler`、`ComputeInternalResolution` を作る。テストを先に書く（下の 1、2）。
3. FLIP を `External/flip` に足し（[libraries](../../rules/libraries.md) の「入れる予定」の行を上の表に移す）、`Tests/Data/Flip/expected.json` を決めたこと 8 の形で作り、`ComputeFlipMean` を作る。テストを先に書く（下の 3）。`--compare` と `--compare-variants` の結果に FLIP の平均を書く。
4. `TaauUpscaler` と `Taau.hlsl` を作り、`DeferredRenderer` の内部解像度とパス 14 を替える。Render Scale 1.0 のとき、06〜13 の画像テストが候補のまま通ることを確かめる（D-TST-12 の (1)）。
5. `RenderPipelineAssetDesc` と Inspector に Upscaler Priority を足す。C# のテストを先に書く（下の 4）。
6. 同梱すると決めた SDK のラッパを 1 つずつ作る。
7. `--upscaler`、`--render-scale`、`--variant-tolerance` を足し、マニフェストの項目と `RunTests.bat` の行を足して回す。方式ごとの FLIP と GPU 時間を記録する。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/UpscalerSelectorTests.cpp
TEST_CASE("the first available upscaler in the priority list is chosen for each environment")
{
    using namespace SDEngine::RenderPipeline;
    constexpr std::array priority{UpscalerKind::Dlss, UpscalerKind::Fsr, UpscalerKind::Xess, UpscalerKind::TemporalAntiAliasingUpscale};
    struct Row { UpscalerEnvironment environment; UpscalerKind expected; };
    const std::array rows{
        Row{{.gpu_vendor = GpuVendor::Nvidia, .has_dlss_sdk = true, .has_fsr_sdk = true, .has_xess_sdk = true}, UpscalerKind::Dlss},
        Row{{.gpu_vendor = GpuVendor::Amd, .has_dlss_sdk = true, .has_fsr_sdk = true, .has_xess_sdk = true}, UpscalerKind::Fsr},
        Row{{.gpu_vendor = GpuVendor::Nvidia, .has_dlss_sdk = false, .has_fsr_sdk = false, .has_xess_sdk = true}, UpscalerKind::Xess},
        Row{{.gpu_vendor = GpuVendor::Other, .has_dlss_sdk = false, .has_fsr_sdk = false, .has_xess_sdk = false},
            UpscalerKind::TemporalAntiAliasingUpscale},
    };
    for (const Row& row : rows)
    {
        CHECK(SelectUpscaler(priority, row.environment) == row.expected);
    }
}

TEST_CASE("an empty priority list still falls back to the built-in TAAU")
{
    using namespace SDEngine::RenderPipeline;
    CHECK(SelectUpscaler({}, UpscalerEnvironment{}) == UpscalerKind::TemporalAntiAliasingUpscale);
}

// Tests/Runtime.Tests/RenderPipeline/UpscaleSettingsTests.cpp
TEST_CASE("internal resolution rounds to even sizes and render scale 1 disables upscaling")
{
    using namespace SDEngine::RenderPipeline;
    CHECK(ComputeInternalResolution({1920, 1080}, 0.6666667f) == Uint2{1280, 720});
    CHECK(ComputeInternalResolution({1920, 1080}, 0.3f) == Uint2{960, 540});   // 最小 0.5 に切る
    CHECK_FALSE(IsUpscaling(1.0f));
}

// Tests/Runtime.Tests/Core/ImageCompareTests.cpp
TEST_CASE("FLIP mean matches the reference implementation")
{
    // External/flip/images/reference.png と test.png を読み、ComputeFlipMean の値が Tests/Data/Flip/expected.json の mean（FLIP の公式のテストの値）と
    // 1e-4 以内であることを確かめる。同じ画像どうしは 0 になることも確かめる
}
```

```csharp
// Tests/Editor.Tests/Inspector/RenderPipelineAssetUpscalerTests.cs
[Fact]
public void MovingAnUpscalerUpIsUndoableAndSavedToYaml()
{
    // Upscaler Priority の 2 行目を上へ動かし、並びが入れ替わること、Undo で戻ること、
    // 保存した YAML の upscalerPriority が入れ替わった整数の並びになり、読み戻すと同じ並びになることを確かめる
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 優先順位リストの選択 | `UpscalerSelectorTests`（L1）: 環境（SDK と GPU の組み合わせ）ごとに、選ばれる方式が表と一致する | doctest の結果（`Build/test-log.txt`） |
| 画像テスト | マニフェストの `test_upscale_<方式>` を、方式ごとの候補と比べる（≤ 1/255、≤ 8/255。決めたことの 3）。FSR / DLSS / XeSS は使える環境だけ。使えなければ終了コード 5 の SKIP（合格に数えず、その方式は「実装済み・未検証」） | `Build/test-results.txt` の行（PASS / FAIL / SKIP）、`manifest.json` の SDK の版 |
| FLIP の平均 ≤ 0.1（暫定） | `L2 upscale-flip-<方式>`: 1 回の実行の中で、ネイティブ 1080p と、720p から 1080p へのアップスケール画像を描き、FLIP の平均を `upscaler_flip_mean` と比べて記録する | `Build/test-results.txt`、記録した値 |
| GPU 時間 ≤ ネイティブの 70%（暫定） | `L2 upscale-time-<方式>`（§3.5 の測り方。`upscaler_frame_time_ratio`）。基準機でないときは SKIP | `Build/perf/upscale_<方式>.json` |
| （補助）Render Scale 1.0 で絵が変わらない | 06〜13 の画像テストが候補のまま通る（D-TST-12 の (1)） | `Build/test-results.txt` |
| ライセンスの確認（Q-RND-03） | 各 SDK のライセンスを調べた結果を、手順 1 で書き、最後の人の確認で報告する | まとまりの表の補足、[99_人の確認](../99_人の確認.md) |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11） | `Build/test-log.txt`、`Build/test-results.txt` |

### 先に要るもの

- TAA とジッタ（FR-RND-06）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、AgX・HDR 出力（FR-PP-07。出力段と合わせて動く。12_描画 §5）
- Render Pipeline Asset の Inspector（FR-INS-09）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、許容値と golden の変更履歴（FR-TST-05）
- Enhanced Barriers への切替（FR-RG-07。`--compare-variants`、`--pass-timings`）

### 実装で確かめること

- FLIP の LDR 版に渡す画像（出力エンコードのあとの sRGB の 8 bit）と、観察の条件（画面の大きさと視距離。FLIP の既定の値を使い、値をコメントに書く）。
- 各 SDK が Arm64（D-ENV-14）の Windows で使えるか。使えないものは、ライセンスと同じく SKIP の理由として記録する。
- TAAU で、内部解像度のジッタの大きさ（内部の 1 画素）と、出力解像度の履歴のずれが、`test_taa` の細い線でちらつかないか（値を記録し、最後の人の確認で見る）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. FSR / DLSS / XeSS は、着手時に 3 つのライセンスを調べて利用者に報告し、同梱できると分かったものだけ [libraries](../../rules/libraries.md) の手順で足す。調べ終わるまでは、自前の TAAU と選択の仕組みを先に作る。
2. FLIP は、この要件を作るときに画像比較の CLI に入れる（D-GI-11 と同じ）。足すときは [libraries](../../rules/libraries.md) の手順に従う。
3. 方式ごとの画像テストは、方式ごとに別の候補を保存し、SDK の版を `Tests/Images/manifest.json` に記録する。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: Upscaler Priority の既定の並びは DLSS、FSR、XeSS、TAAU の順にし、TAAU はいつも使える最後の受け皿にする。`.renderpipeline` には `upscalerPriority` の整数の並び（`UpscalerKind` の値）で書く。理由: GPU が対応する方式が先に選ばれ、並びは Inspector とファイルの 1 行で変えられる。
5. 自己解決（D-PH-31）: ライセンスの報告は、利用者の返事を待たずに手順 1 で書き、ライセンスの文面で同梱できると判断できたものだけを足して進める。判断できないものは足さず、その方式は SKIP（「実装済み・未検証」）として理由を記録し、最後の人の確認で報告する。理由: D-PH-31 のとおり止まらずに進め、足すかどうかを後から変えてもラッパ 1 つの追加で済む。
6. 自己解決（D-PH-31）: Render Scale が 1.0 のときはアップスケーラを使わず、FR-RND-06 の TAA（カメラの Anti-aliasing）のままにする。1.0 未満のときは、カメラの Anti-aliasing に関わらず、選んだアップスケーラがパス 14 を担い、ジッタを入れる。理由: 既定（1.0）で今の画像テストを変えず、アップスケールの有無が Render Scale の 1 つの値で決まる。
7. 自己解決（D-PH-31）: 画像テストのシーンは `test_taa`（細い線と高いコントラストの縁）を使い、方式ごとの画像はマニフェストの `scene` と `args` で描く（新しいシーンを作らない）。FLIP と時間の暫定値は `tolerances.json` の `upscaler_flip_mean`（0.1）と `upscaler_frame_time_ratio`（0.7）に置き、`--compare-variants` に `--variant-tolerance` で行を選ばせる。理由: TAA と同じ見えにくい所で比べられ、暫定値を変えるときも 1 行で済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

8. FLIP は、NVIDIA の公式のリポジトリ（https://github.com/NVlabs/flip 、BSD-3-Clause）の v1.6（commit `7967578`。タグが無いのでコミットで固定する。入れるときに新しい版が出ていれば、その版にする）を git submodule で `External/flip` に入れ、C++ の 1 つのヘッダ `src/cpp/FLIP.h` の LDR-FLIP を使う（[libraries](../../rules/libraries.md) の「入れる予定」）。`Tests/Data/Flip/expected.json` は、新しく値を求めず、固定したコミットの公式のテスト（`src/tests/test.py`）が同じ 2 枚（`images/reference.png`、`test.png`）に期待する LDR の平均（`expected_ldr_mean`。2026-11-23 の main では 0.159693。67 ppd の既定の観察の条件）を写して作る。欄は `mean`、`ppd`、`source`（リポジトリ、コミット、ファイルと変数の名前）。版を上げたときは、その版の `test.py` の値に写し直す。理由: 参照実装のツールを Arm64 で別にビルドせずに、公式が確かめた値で比べられ、画像も submodule のものを読むだけで新しく作らない。
9. GPU フレーム時間は、FR-DBG-03 の `--pass-timings` で測る（FR-RG-07 の決めたこと 6。新しい引数を作らない）。理由: GPU フレーム時間を測る引数を 1 つにそろえる。

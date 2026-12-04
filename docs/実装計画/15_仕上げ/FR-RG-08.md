# FR-RG-08 Async Compute へのパス振り分け

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2）、D-RG-07、D-ENG-09、D-TST-09、D-ENG-57、U-03、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 14、[40_検証](../../仕様書/品質/40_検証.md) §3.5、[cpp-runtime](../../rules/cpp-runtime.md)、[coding-style](../../rules/coding-style.md) から作った。キューの型は「Render Graph 情報のデバッガ連携」（FR-RG-06）で `Graphics` だけの形で作った `RenderGraph/QueueType.h` の `QueueType` に `Compute` を足す。時間の計測は「パスごとの PIX マーカーとタイムスタンプ」（FR-RG-05）の `GpuTimer`、`TimestampQuery` を広げる。2 つの版の比較と GPU フレーム時間の比は、「Enhanced Barriers への切替」（FR-RG-07）で作った `--compare-variants`、`--pass-timings`（FR-DBG-03 で作ったもの）、`Tools/Test-FrameTimeRatio.ps1`、`tolerances.json` の `variant_frame_time_ratio` をそのまま使う。

### 受け入れ条件（仕様書のまま）

確定: 画像テストが一致する。「PIX で前後を記録する」に替えて、

- (a) Async 版と、同じパスを全部グラフィックスのキューに置いた版の画像の差が、画像テストの行の範囲内。
- (b) Render Graph の出力で、対象のパス（SCGI、GTAO）のキューが Compute。

2 つのキューのパスの区間が重なることは、暫定の方法（案）で進める: `GetClockCalibration` で 2 つのキューの時計を突き合わせて判定し、突き合わせができなければこの条件を外して記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 14）。フレーム時間は、暫定値（案）同期版の 105% 以下で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/Device.h/.cpp`（足す） | `GetComputeQueue()`、`GetClockCalibration(QueueKind)`、`GetTimestampFrequency(QueueKind)` | `D3D12_COMMAND_LIST_TYPE_COMPUTE` のキューを作る。キューごとの `GetClockCalibration`（GPU と CPU の時刻の組）と `GetTimestampFrequency` を返す。失敗は `Result` で返す（突き合わせができないとき、決めたこと 5） |
| RenderHardwareInterface | `RenderHardwareInterface/QueueKind.h` | `SDEngine::RenderHardwareInterface::QueueKind` | `Direct = 0`、`Compute = 1`。RHI の中のキューの種類（RenderGraph の `QueueType` とは別。RenderGraph が写す） |
| RenderHardwareInterface | `RenderHardwareInterface/CommandAllocatorPool.h/.cpp`、`CommandList.h/.cpp`、`FrameResources.h/.cpp`（足す） | — | コンピュートのコマンドリストとアロケータのプールを、フレーム・イン・フライト（D-ENG-09）の分だけ持つ。`Fence` でキューの間を待ち合わせる（`Signal` / `Wait`） |
| RenderHardwareInterface | `RenderHardwareInterface/ResourceState.h/.cpp`（足す） | `ResourceState::NonPixelShaderResource` | コンピュートのキューで読む状態。後ろに足す（値を振り直さない）。Enhanced の表（FR-RG-07 の `ToEnhancedBarrier`）にも 1 行足す |
| RenderHardwareInterface | `RenderHardwareInterface/TimestampQuery.h/.cpp`（足す） | — | コンピュートのキュー用のクエリのヒープと読み戻しを持つ |
| RenderGraph | `RenderGraph/QueueType.h`（足す） | `QueueType::Compute` | `Graphics = 0`、`Compute = 1` |
| RenderGraph | `RenderGraph/RenderGraphBuilder.h/.cpp`（足す） | `SetQueue(QueueType)` | パスの登録で、そのパスのキューを選ぶ。既定は `Graphics` |
| RenderGraph | `RenderGraph/RenderGraph.h/.cpp`、`RenderGraphCompiler.h/.cpp`（足す） | `RenderPass::queue`、`CompiledGraph::queue_syncs`、`QueueSync`、`PlanQueueSyncs()`、`SetAsyncComputeEnabled()` | コンパイルで、キューをまたぐ依存（`PassDependency` の 2 つのパスのキューが違うもの）ごとに、書いた側のあとの `Signal` と読む側の前の `Wait` を 1 組入れる。同じ組のキューの間で、前の待ち合わせが覆う依存は入れない（本数を減らす）。キューをまたぐリソースは、グラフィックスのキューの側で、コンピュートで使える状態（`UnorderedAccess`、`NonPixelShaderResource`、`Common`）に遷移させる（決めたこと 4）。`SetAsyncComputeEnabled(false)` のときは、すべてのパスを `Graphics` として計画する（(a) の比べる版） |
| RenderGraph | `RenderGraph/RenderGraph.cpp`（足す） | `Execute()` | キューごとにコマンドリストを記録し、待ち合わせの順に投入する。記録はシングルスレッドのまま（D-ENG-09） |
| RenderGraph | `RenderGraph/GpuTimer.h/.cpp`（FR-RG-05 で作ったもの。足す） | `PassTiming::queue`、`begin_us`、`end_us`、`ToCommonTimeline()`、`MeasureQueueOverlap()` | コンピュートのキューのタイムスタンプも取り、`GetClockCalibration` で 2 つのキューの時刻を CPU の時刻（QPC）の軸にそろえる。`MeasureQueueOverlap` は、Compute のパスとグラフィックスのパスの区間が重なる長さ（µs）を返す（GPU を使わない関数） |
| RenderGraph | `RenderGraph/RenderGraphSnapshot.h`（`PassInfo::queue`）、`RenderGraph/RenderGraph.cpp` の `CaptureSnapshot`、`RenderGraph/RenderGraphSnapshotJson.cpp` の `ToJson`（FR-RG-06 で作ったもの。足す） | — | `CaptureSnapshot` で `PassInfo::queue` に `RenderPass::queue` を写す（`SetAsyncComputeEnabled(false)` のときは `Graphics`）。`ToJson` に `queue` を書く |
| RenderPipeline | `RenderPipeline/ScreenSpace/GtaoPass.h/.cpp`、`Runtime/Shaders/ScreenSpace/Gtao.hlsl`、`GtaoUpsample.hlsl`（「GTAO と SSR」FR-RND-07 で作ったもの。変える） | `AddGtaoPasses` | D-RND-12 により、GTAO をピクセルシェーダからコンピュートシェーダに書き直す。`CreateR32Pipeline`（VSMain/PSMain、`GraphicsPipelineState`、`Draw(3)`）を、`ComputePipelineState`、`CSMain`、`ShaderStage::Compute`（cs_6_6）、`Dispatch` に替える。出力の R32Float は UAV で書く。「GTAO」のパスを `SetQueue(QueueType::Compute)` で登録する。「GTAO Upsample」もコンピュートにするが、グラフィックスのキューに残す。深度のピラミッドもグラフィックスに残す。GTAO の画像が変わるので golden の更新が要る。画像の承認の流れで更新する |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCache.cpp`（`SurfaceCache::AddPasses`。impl/13 の時点のコード。「SCGI のキャッシュ本体」FR-GI-03 で作ったもの。変える） | — | `SurfaceCacheAllocate`、`SurfaceCacheSchedule`、`SurfaceCacheTrace`、`SurfaceCacheEvict` の 4 つに `SetQueue(QueueType::Compute)` を足す（決めたことの 2）。`SurfaceCacheGatherSamples` から後（Resolve の流れ。FR-GI-04）はグラフィックスに残す。キューの割り当てはこの要件で決める。4 つのパスの読み書きの宣言、`final_state`、`SurfaceCacheQueueTests` は「GI の Async Compute 実行」（FR-GI-07）で作る |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`（`ApplyVariantSetting`）、`App/GraphicsContext.cpp`、`App/HeadlessRun.cpp`、`TestScenes.h/.cpp`、`VariantComparison.cpp`（足す。`--barrier-mode` と同じ道。D-PH-53） | — | `--async-compute <on\|off>`（既定 `on`）を `CommandLine.cpp` に足し、`GraphicsContext.cpp` と `HeadlessRun.cpp` の request を通して、`TestScenes.cpp` で `graph.SetAsyncComputeEnabled` に渡す。`--dump-render-graph <出力>`（最後のフレームのスナップショットを `ToJson` で書く）は `HeadlessRun.cpp` に足す。`--compare-variants async-compute=off,on`（FR-RG-07）で使える設定として、`ApplyVariantSetting` に `async-compute` を登録する。`--compare-variants` のときの `--pass-timings` の JSON に、Async 版の `queueOverlapUs` と `clockCalibration`（`"ok"` / `"unavailable"`）を `VariantComparison.cpp` で足す。引数の名前は、実装者が報告し、進める役が `main` で [40_検証](../../仕様書/品質/40_検証.md) の起動の引数の注に足す（D-PH-62） |
| ツール | `Tools/Test-RenderGraphQueues.ps1` | — | `--dump-render-graph` の JSON を読み、名前で指定したパスの `queue` が `Compute` かを出す（(b)） |
| ツール | `Tools/Test-FrameTimeRatio.ps1`（FR-RG-07 で作ったもの。足す） | `-RequireOverlap` | `queueOverlapUs > 0` を確かめる。`clockCalibration` が `unavailable` なら、この条件を外して「SKIP: 時計の突き合わせができない」と出す |
| テスト | `Tests/Runtime.Tests/RenderGraph/AsyncComputePlanTests.cpp` | — | キューの割り当て、待ち合わせの組、全部グラフィックスの版、スナップショットのキュー（CPU。デバイス無し） |
| テスト | `Tests/Runtime.Tests/RenderGraph/QueueOverlapTests.cpp` | — | 時計の突き合わせと区間の重なりの計算（CPU。与えた値） |
| テスト | `Tests/RunTests.bat`（変える） | — | L2 に 3 行: `L2 async-variants`（`--scene test_sponza --resolution 1920x1080 --compare-variants async-compute=off,on --debug-layer --gpu-validation`）、`L2 async-queues`（`--dump-render-graph` と `Test-RenderGraphQueues.ps1`）、`L2 async-frame-time`（`--frames 720 --pass-timings Build/perf/async.json` と `Test-FrameTimeRatio.ps1 -RequireOverlap`）。GI の Async Compute 実行（FR-GI-07）も同じ 3 行で判定する。ただし `async-frame-time` は RunTests に入れず、まとまりの終わりに、Release の Runtime.exe で専用のスクリプト（`Tools/Test-FrameTimeRatio.ps1`）を回して判定する（D-TST-24）。RunTests に足すのは `async-variants` と `async-queues` の 2 行 |

- Sponza が無いときは、3 行とも終了コード 5 で理由を付けた SKIP（D-TST-09）。
- Render Graph がバッファのハンドル（SCGI のキャッシュ。FR-GI-03 で足すもの）を持つときは、テクスチャと同じ規則で待ち合わせと状態を決める。

### 手順

1. `QueueType::Compute`、`SetQueue`、`PlanQueueSyncs`、`SetAsyncComputeEnabled` を作る。テストを先に書く（下の 1、2）。
2. `MeasureQueueOverlap` と `ToCommonTimeline` を作る。テストを先に書く（下の 3）。
3. RHI にコンピュートのキュー、プール、タイムスタンプ、`NonPixelShaderResource` を足す。既存の L1 と L2 が通ることを確かめる（まだどのパスも `Compute` にしない）。
4. `Execute` をキューごとの記録と投入にする。テスト用の小さなグラフ（コンピュートで UAV に書き、グラフィックスで読む）をヘッドレスで回し、Debug Layer の警告が 0 であることを確かめる。
5. GTAO をコンピュートシェーダに書き直し（D-RND-12）、GTAO と SCGI の 4 つのパスを `Compute` にする。`--async-compute`、`--dump-render-graph` を足し、`Test-RenderGraphQueues.ps1` を作る。
6. `RunTests.bat` に `async-variants` と `async-queues` の 2 行を足す。要件の動作検証は、Debug で、関係するプロジェクトのビルドと、受け入れ条件のテストだけを回す（D-PH-50）。全体の `RunTests.bat` と、Release でのフレーム時間と重なり（`Test-FrameTimeRatio.ps1 -RequireOverlap`。D-TST-24）は、まとまりの終わりに回す。測った比と重なりは報告し、進める役が `main` で、まとまりの表の補足と [実装で確定すること](../../仕様書/実装で確定すること.md) の行に書く（D-PH-62）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderGraph/AsyncComputePlanTests.cpp
TEST_CASE("a compute pass between graphics passes gets one signal and one wait on each side")
{
    using namespace SDEngine::RenderGraph;
    RenderGraph graph;
    // Depth（Graphics が書く）→ Gtao（Compute が Depth を読み AO を書く）→ Lighting（Graphics が AO を読む）→ 出力
    Tests::BuildAsyncComputeGraph(graph);
    const CompiledGraph& compiled = graph.Compile();
    REQUIRE(compiled.queue_syncs.size() == 2);
    CHECK(compiled.queue_syncs[0].signal_queue == QueueType::Graphics);   // Depth のあと
    CHECK(compiled.queue_syncs[0].wait_queue == QueueType::Compute);      // Gtao の前
    CHECK(compiled.queue_syncs[1].signal_queue == QueueType::Compute);    // Gtao のあと
    CHECK(compiled.queue_syncs[1].wait_queue == QueueType::Graphics);     // Lighting の前
}

TEST_CASE("disabling async compute plans every pass on the graphics queue without syncs")
{
    using namespace SDEngine::RenderGraph;
    RenderGraph graph;
    graph.SetAsyncComputeEnabled(false);
    Tests::BuildAsyncComputeGraph(graph);
    const CompiledGraph& compiled = graph.Compile();
    CHECK(compiled.queue_syncs.empty());
    const RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
    for (const PassInfo& pass : snapshot.passes)
    {
        CHECK(pass.queue == QueueType::Graphics);
    }
}

TEST_CASE("resources crossing to the compute queue are left in a state the compute queue accepts")
{
    // Depth の DepthWrite から、Gtao の前に Graphics の側で NonPixelShaderResource へ遷移していること、
    // Compute の側の計画に PixelShaderResource と RenderTarget が無いことを確かめる
}

// Tests/Runtime.Tests/RenderGraph/QueueOverlapTests.cpp
TEST_CASE("calibrated timestamps from two queues are placed on one timeline and their overlap is measured")
{
    using namespace SDEngine::RenderGraph;
    // Direct: 周波数 1 MHz、較正 (gpu 1000, cpu 50000)。Compute: 周波数 2 MHz、較正 (gpu 4000, cpu 50000)。CPU は 1 MHz の QPC
    const ClockCalibration direct{.gpu_ticks = 1000, .cpu_ticks = 50000, .gpu_frequency = 1'000'000, .cpu_frequency = 1'000'000};
    const ClockCalibration compute{.gpu_ticks = 4000, .cpu_ticks = 50000, .gpu_frequency = 2'000'000, .cpu_frequency = 1'000'000};
    std::array<PassTiming, 2> timings{
        MakeTiming(QueueType::Graphics, ToCommonTimeline(direct, 1100), ToCommonTimeline(direct, 1300)),   // 100〜300 µs
        MakeTiming(QueueType::Compute, ToCommonTimeline(compute, 4400), ToCommonTimeline(compute, 4800)),  // 200〜400 µs
    };
    CHECK(MeasureQueueOverlap(timings) == doctest::Approx(100.0));
}

TEST_CASE("passes on the same queue never count as overlap")
{
    // Graphics のパス 2 つの区間が重なっていても、MeasureQueueOverlap が 0 を返すことを確かめる
}
```

- `Tests::BuildAsyncComputeGraph` と `MakeTiming` は `Tests/Runtime.Tests/Common/` に置く（FR-RG-07 の `BuildDeferredShapedGraph` と同じ場所）。`ClockCalibration` は `GpuTimer.h` に置く。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) Async 版と同期版の画像の差が範囲内 | `L2 async-variants`: `test_sponza`、1080p（決めたことの 1）を 2 つの版で 1 回の実行の中で描き、2 枚を比べる（≤ 1/255、≤ 8/255）。Sponza が無いときは理由を付けて SKIP（D-TST-09） | `Build/test-results.txt` の行 |
| (b) SCGI と GTAO のキューが Compute | `AsyncComputePlanTests`（L1）と、`L2 async-queues`（実際のフレームのスナップショットで、GTAO と SCGI の 4 つのパスの `queue` が `Compute`） | doctest の結果、`Build/test-results.txt` の行 |
| 区間の重なり（暫定の方法） | `QueueOverlapTests`（L1）と、まとまりの終わりに Release で回す `Test-FrameTimeRatio.ps1 -RequireOverlap` の `queueOverlapUs > 0`（D-TST-24）。突き合わせができなければ、この条件を外して記録する（SKIP と理由） | `Build/perf/async.json`、スクリプトの出力 |
| フレーム時間 ≤ 105%（暫定） | まとまりの終わりに、Release の Runtime.exe で `Test-FrameTimeRatio.ps1` を回す（§3.5 の測り方。`variant_frame_time_ratio`。D-TST-24）。比を報告する。基準機でないときは SKIP。105% は暫定値。置き場は `docs/仕様書/実装で確定すること.md`（D-DOC-126）。暫定の許容値での FAIL は記録し、まとまりはマージしてよい（D-TST-25） | `Build/perf/async.json`、スクリプトの出力 |
| Debug Layer のエラーと警告が 0 | `L2 async-variants` を `--debug-layer --gpu-validation` で回す（NFR-02） | `Build/test-log.txt` |
| （共通）毎フレームのヒープ確保 0 | NFR-11 の判定。まとまりの終わりに、Release の Runtime.exe で専用のスクリプトを回す（D-TST-24）。`queue_syncs` とキューごとの記録の並びは使い回す | スクリプトの出力 |

### 先に要るもの

- Render Graph のパス登録（FR-RG-01）〜Render Graph 情報のデバッガ連携（FR-RG-06）
- Enhanced Barriers への切替（FR-RG-07。表の並びで先。`--compare-variants`、`--pass-timings`、`variant_frame_time_ratio`）
- GTAO と SSR（FR-RND-07）、SCGI のキャッシュ本体（FR-GI-03）、SCGI の Resolve とライティング合成（FR-GI-04）

### 実装で確かめること

- コンピュートのキューで `D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE` から `UNORDERED_ACCESS` への遷移が Debug Layer の警告なしに出せるか（Enhanced のときは `COMPUTE_QUEUE_*` の Layout を使うか、`COMMON` にするか）。
- RTX Spark N1X で、コンピュートのキューのタイムスタンプと `GetClockCalibration` が使えるか。使えなければ、重なりの条件を外して記録する（決めたこと 5）。
- GTAO の入力（深度のピラミッド）の待ち合わせで、グラフィックスのキューが止まる時間（重なりが小さいときは、ピラミッドを前のフレームの終わりに回すかを、測った値を見て記録する。変えるのは記録のあと）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. (a) とフレーム時間は、`test_sponza`、1080p で測る。GTAO と SCGI の両方が動き、NFR-07 と同じ条件になる。
2. コンピュートのキューには、SCGI のキャッシュの更新の Allocate、Schedule、Trace、Evict の 4 つを置き、画面に出す Resolve 以降はグラフィックスのキューに残す。重い Trace を、ほかのパスと重ねるため。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: 全部をグラフィックスに置く版は、起動の引数 `--async-compute off` と `RenderGraph::SetAsyncComputeEnabled(false)` で選び、比較は FR-RG-07 の `--compare-variants async-compute=off,on` で行う。理由: パスの登録のコードを変えずに 2 つの版を作れ、比べ方も FR-RG-07、SER と 1 つにそろう。
4. 自己解決（D-PH-31）: キューをまたぐリソースの状態の遷移は、すべてグラフィックスのキューの側で行い、コンピュートのキューのパスは `UnorderedAccess`、`NonPixelShaderResource`、`Common` だけを使う（`ResourceState` に `NonPixelShaderResource` を後ろに足す）。理由: コンピュートのキューで出せない遷移を計画の段階で作らずに済み、対象のパスを足しても規則が変わらない。
5. 自己解決（D-PH-31）: 区間の重なりは、2 つのキューの `GetClockCalibration` で CPU の時刻の軸にそろえた区間で測り、どちらかの `GetClockCalibration` が失敗したら JSON に `clockCalibration: "unavailable"` を書いて、その条件を SKIP（理由付き）にする。理由: [実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 14 の暫定の方法のままで、できないときの扱いが結果の行に残る。
6. 自己解決（D-PH-31）: (b) は、実際のフレームの Render Graph の出力で判定するため、`--dump-render-graph <出力>` で最後のフレームのスナップショット（FR-RG-06 の JSON と同じ形）を書き出す。理由: エディタをつながずに Render Graph の出力を確かめられ、ほかの要件もパスの構成を同じ方法で確かめられる。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

7. GPU フレーム時間は、新しい引数を作らず、「パスごとの GPU 時間」（FR-DBG-03）で作った `--pass-timings <出力>` で測る（NFR-07 の決めたこと 5）。`--compare-variants` と一緒に渡すと、設定ごとの `frame_ms`（最初の 120 フレームを捨てた残りの平均。§3.5 の測り方では `--frames 720`）と比を同じ JSON に書く。理由: GPU フレーム時間を測る引数を 1 つにそろえる（FR-RG-07 の決めたこと 6）。

### 決めたこと（2026-12-04。利用者の答え）

8. 決めたことの 1 を置き換える。今の `test_sponza` の Render Graph には GTAO も SCGI も無いため、(a) とフレーム時間は、GTAO と SCGI の両方が Render Graph に入る、すでにあるシーン（デモの GI のシーンなど）で、1080p で測る。`test_sponza` に GTAO と SCGI を足すことはしない。どのシーンにしたかは、コミットの本文の `自己解決:` の行に書く。利用者の答えは「判定のシーンを変える」（D-RG-09。D-RG-08 を置き換えた）。

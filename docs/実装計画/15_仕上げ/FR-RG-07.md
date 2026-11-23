# FR-RG-07 Enhanced Barriers への切替

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2）、D-RG-02、D-TST-09、D-ENG-57、D-EDT-16、U-03、[40_検証](../../仕様書/品質/40_検証.md) §3.5、§3.7、[実装で確定すること](../../仕様書/実装で確定すること.md)、[cpp-runtime](../../rules/cpp-runtime.md)、[coding-style](../../rules/coding-style.md) から作った。バリアの計画は、今のコードの `RenderGraph/RenderGraphCompiler.h` の `PlanBarriers()`（「実行順とバリアの自動決定」FR-RG-02）と、`RenderHardwareInterface/ResourceState.h` の `ResourceState`、`ResourceTransition`、`CommandList::ResourceBarriers()` に合わせた。Render Graph の出力は「Render Graph 情報のデバッガ連携」（FR-RG-06）の `RenderGraphSnapshot` に足す。

### 受け入れ条件（仕様書のまま）

確定: 画像テストが一致する。「PIX で前後を記録する」に替えて、

- (a) Enhanced Barriers 版と従来版を同じシーンで描き、画像の差が画像テストの行の範囲内（golden を使わない比較）。
- (b) GPU-Based Validation とバリアの警告が 0。
- (c) Render Graph の出力にバリアの方式と本数を残し、Enhanced 版の本数が従来版より多くない。

GPU フレーム時間の平均は、暫定値（案）従来版の 105% 以下で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。105% に根拠は無い）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/BarrierMode.h` | `SDEngine::RenderHardwareInterface::BarrierMode` | `Legacy = 0`、`Enhanced = 1`（値を明示する。D-ENG-62 (1) と同じ書き方）。公開ヘッダに `d3d12.h` を出さない |
| RenderHardwareInterface | `RenderHardwareInterface/ResourceState.h/.cpp`（足す） | `EnhancedBarrierDesc`、`ToEnhancedBarrier(ResourceState)` | `ResourceState` の 1 つの値を、Enhanced Barriers の Sync / Access / Layout の組に変える表（決めたこと 2）。`.cpp` で `D3D12_BARRIER_SYNC`、`D3D12_BARRIER_ACCESS`、`D3D12_BARRIER_LAYOUT` に変える。表は 1 か所に置き、`ResourceState` に値を足したら表にも足す（足し忘れは `Check` で止める） |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `SetBarrierMode()`、`ResourceBarriers()`、`AliasingBarrier()` | 方式を持ち、`ResourceBarriers(span<const ResourceTransition>)` が、`Legacy` なら今の `ResourceBarrier`、`Enhanced` なら `ID3D12GraphicsCommandList7::Barrier` の `D3D12_TEXTURE_BARRIER` の並び 1 回で出す。エイリアシングは Enhanced では前の Layout を `UNDEFINED` にし `D3D12_TEXTURE_BARRIER_FLAG_DISCARD` を付ける。呼ぶ側（RenderGraph）は方式を知らない |
| RenderHardwareInterface | `RenderHardwareInterface/Texture.h/.cpp`（足す） | `GetLayout()`、`SetLayout()` | Enhanced のときの今の Layout を持つ（今の `GetState()` と並べる。方式を切り替えても、遷移の計画は `ResourceState` のまま） |
| RenderHardwareInterface | `RenderHardwareInterface/Device.h/.cpp`（足す） | `SupportsEnhancedBarriers()` | `CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12)` の `EnhancedBarriersSupported` を読み、起動ログに 1 行書く（`--print-environment` にも出す。NFR-01） |
| RenderGraph | `RenderGraph/RenderGraphCompiler.h/.cpp`（足す） | `CountEmittedBarriers()` | `PlanBarriers()` の結果から、方式ごとに実際に出す本数を数える。Enhanced では、前後の Sync / Access / Layout が同じになる遷移（たとえば読むだけの状態どうしで Layout が同じもの）を出さない（決めたこと 3） |
| RenderGraph | `RenderGraph/RenderGraph.h/.cpp`（足す） | `CompiledGraph::barrier_mode`、`CompiledGraph::emitted_barrier_count`、`SetBarrierMode()` | `Compile()` で本数を数えて残す。`EmitBarriers()` は Enhanced で出さない遷移を飛ばす（計画は 1 つ、出し方だけが違う） |
| RenderGraph | `RenderGraph/RenderGraphSnapshot.h/.cpp`、`RenderGraphSnapshotJson.cpp`（FR-RG-06 で作ったもの。足す） | `RenderGraphSnapshot::barrier_mode`、`barrier_count` | (c) の「Render Graph の出力に方式と本数を残す」。JSON には `barrierMode`（`"legacy"` / `"enhanced"`）と `barrierCount` を足す。Render Graph Viewer（FR-DBG-04）は値を出すだけ（表示を足すのは要るとき） |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`（デモ v1 FR-DEMO-01 で作ったもの。足す）、`main.cpp` | — | `--barrier-mode <legacy\|enhanced>`（既定 `enhanced`。使えないときは `legacy` にしてログに書く）と、汎用の `--compare-variants <設定>=<値A>,<値B>`（決めたこと 4）を足す。名前は作るときに [40_検証](../../仕様書/品質/40_検証.md) の起動の引数の注に足す（「名前を書いていない引数は、作るときに名前を決めてこの注に足す」） |
| Runtime.exe | `Runtime/Runtime/VariantComparison.h/.cpp` | `RunVariantComparison()` | 同じシーンを 2 つの設定で順に描き、最後のフレームの出力を `CompareImages`（`Core/ImageCompare`）で比べ、`tolerances.json` の画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）で判定する。`--pass-timings <出力>`（FR-DBG-03 で作ったもの。決めたこと 6）があれば、設定ごとに §3.5 の測り方（`--frames 720` で、120 フレームを捨て、600 フレームの平均）で GPU フレーム時間を測り、FR-DBG-03 の JSON に、設定ごとの `frame_ms`、比、Render Graph の方式と本数を足して書く（アダプタ名は FR-DBG-03 の欄）。終了コードは D-ENG-57（0 PASS、1 FAIL、5 データが無い） |
| ツール | `Tools/Test-FrameTimeRatio.ps1` | — | `--pass-timings` と `--compare-variants` の JSON を読み、比を `Tests/tolerances.json` の行（`-Tolerance <行の名前>`。既定は `variant_frame_time_ratio`、暫定 1.05。決めたこと 5）と比べて PASS / FAIL を出す。アダプタ名に RTX Spark N1X が無ければ値を出して SKIP（§3.5） |
| テスト | `Tests/Runtime.Tests/RenderHardwareInterface/EnhancedBarrierMappingTests.cpp` | — | `ToEnhancedBarrier` の表がすべての `ResourceState` を覆い、読む状態の Access に書き込みが入らないこと（CPU） |
| テスト | `Tests/Runtime.Tests/RenderGraph/BarrierCountTests.cpp` | — | (c) の CPU テスト。Deferred の形の Render Graph（FR-RG-02 のテストのグラフに、GBuffer → Lighting → Post の並びを足したもの）を、デバイス無しで 2 つの方式でコンパイルし、Enhanced の本数が従来以下で、スナップショットの JSON に方式と本数が出ること |
| テスト | `Tests/RunTests.bat`（変える） | — | L2 に 2 行を足す: `L2 barrier-variants`（`--scene test_sponza --resolution 1920x1080 --compare-variants barrier-mode=legacy,enhanced --debug-layer --gpu-validation`）と `L2 barrier-frame-time`（同じ引数に `--frames 720 --pass-timings Build/perf/barrier.json` を付け、`Test-FrameTimeRatio.ps1` で判定） |

- Sponza は `Tools/GetSponza.ps1` で `Tests/Data/Sponza/` に取る。無いときは終了コード 5 で、理由を付けた SKIP にする（D-TST-09。SKIP は合格に数えない）。
- 方式は `CommandList` の中だけで切り替える。RenderGraph と各パスのコードは方式を知らない（後から Enhanced だけにするときも `CommandList` を変えるだけで済む）。

### 手順

1. `BarrierMode`、`EnhancedBarrierDesc`、`ToEnhancedBarrier` を作る。テストを先に書く（下の 1）。
2. `CountEmittedBarriers` と `CompiledGraph` の本数を作り、スナップショットに足す。テストを先に書く（下の 2）。
3. `Device::SupportsEnhancedBarriers`、`CommandList` の方式の切り替え、`Texture` の Layout を作る。既存の L1 と L2 がすべて `legacy` で通ることを確かめてから、既定を `enhanced` にして通ることを確かめる。
4. `--barrier-mode`、`--compare-variants` と `VariantComparison` を作り、`--compare-variants` のときの `--pass-timings` の書き方を足す（決めたこと 6）。40_検証 の引数の注に名前を足す。
5. `Tests/tolerances.json` に `variant_frame_time_ratio` を足し、40_検証 §3.9 の変更履歴に書く（D-TST-04。FR-TST-05 の手順）。`Test-FrameTimeRatio.ps1` を作る。
6. `RunTests.bat` に 2 行を足し、回す。比と本数を、まとまりの表の補足と [実装で確定すること](../../仕様書/実装で確定すること.md) の行に沿って記録する。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderHardwareInterface/EnhancedBarrierMappingTests.cpp
TEST_CASE("every resource state has an enhanced barrier mapping and read states never carry write access")
{
    using namespace SDEngine::RenderHardwareInterface;
    for (const ResourceState state : {ResourceState::Common, ResourceState::Present, ResourceState::RenderTarget,
                                      ResourceState::DepthWrite, ResourceState::DepthRead,
                                      ResourceState::PixelShaderResource, ResourceState::UnorderedAccess,
                                      ResourceState::CopySource, ResourceState::CopyDest})
    {
        const EnhancedBarrierDesc desc = ToEnhancedBarrier(state);
        CHECK(desc.is_valid);
        if (state == ResourceState::DepthRead || state == ResourceState::PixelShaderResource ||
            state == ResourceState::CopySource)
        {
            CHECK_FALSE(desc.has_write_access);
        }
    }
}

// Tests/Runtime.Tests/RenderGraph/BarrierCountTests.cpp
TEST_CASE("enhanced barriers never emit more barriers than legacy barriers for the deferred shaped graph")
{
    using namespace SDEngine::RenderGraph;
    RenderGraph legacy_graph;
    RenderGraph enhanced_graph;
    Tests::BuildDeferredShapedGraph(legacy_graph);   // GBuffer → Lighting → Post → 出力（FR-RG-02 のテストのグラフを広げる）
    Tests::BuildDeferredShapedGraph(enhanced_graph);
    legacy_graph.SetBarrierMode(SDEngine::RenderHardwareInterface::BarrierMode::Legacy);
    enhanced_graph.SetBarrierMode(SDEngine::RenderHardwareInterface::BarrierMode::Enhanced);
    const auto& legacy = legacy_graph.Compile();
    const auto& enhanced = enhanced_graph.Compile();
    CHECK(enhanced.emitted_barrier_count <= legacy.emitted_barrier_count);
    CHECK(legacy.emitted_barrier_count > 0);
}

TEST_CASE("render graph snapshot json keeps the barrier mode and count")
{
    // Enhanced でコンパイルしたスナップショットの JSON に "barrierMode": "enhanced" と、
    // CompiledGraph::emitted_barrier_count と同じ "barrierCount" があることを確かめる
}
```

- `Tests::BuildDeferredShapedGraph` は、FR-RG-02 のテストのグラフを組む関数（`Tests/Runtime.Tests/Common/`）に足す。名前は FR-RG-02 のテストに合わせる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) 2 つの版の画像の差が画像テストの行の範囲内 | `L2 barrier-variants`: `test_sponza`、1080p（決めたことの 1）を 2 つの方式で 1 回の実行の中で描き、2 枚を比べる（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255。golden を使わない）。Sponza が無いときは理由を付けて SKIP（D-TST-09） | `Build/test-results.txt` の行 |
| (b) GPU-Based Validation とバリアの警告が 0 | 同じ行を `--debug-layer --gpu-validation` で回し、Debug Layer のメッセージの数が 0（NFR-02） | `Build/test-log.txt` |
| (c) Enhanced 版の本数が従来版以下 | `BarrierCountTests`（L1）と、`L2 barrier-frame-time` の JSON の 2 つの版の `barrierCount` | doctest の結果、`Build/perf/barrier.json` |
| GPU フレーム時間 ≤ 105%（暫定） | `L2 barrier-frame-time`（§3.5 の測り方）。比を記録する。基準機でないときは SKIP | `Build/perf/barrier.json`、`Build/test-results.txt` |
| （共通）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release、`--count-allocations`）。Enhanced の `D3D12_TEXTURE_BARRIER` の並びは使い回す | `Build/test-results.txt` |

### 先に要るもの

- 実行順とバリアの自動決定（FR-RG-02）、Render Graph 情報のデバッガ連携（FR-RG-06。出力に方式と本数を足す）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、許容値と golden の変更履歴（FR-TST-05）、パスごとの GPU 時間（FR-DBG-03。`--resolution`）
- 比べるシーンで有効な描画の機能がそろっていること（13 Surface Cache GI まで）

### 実装で確かめること

- 開発機（RTX Spark N1X）と今の Agility SDK で `EnhancedBarriersSupported` が true か。false なら (a)〜(c) は SKIP にし、理由を記録する。
- `ResourceState::Present` と `Common` の Enhanced の Layout（`PRESENT` と `COMMON`）で、スワップチェーンの遷移に Debug Layer の警告が出ないか。
- 読むだけの状態どうしの遷移（`DepthRead` → `PixelShaderResource` など）で、Enhanced の Layout をそろえられるか（`DEPTH_STENCIL_READ` と `SHADER_RESOURCE` は別の Layout なので、本数が減らないことがある。減らなくても (c) は「多くない」で通る）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. (a) と GPU フレーム時間は、`test_sponza`、1080p で測る。NFR-07 と同じ条件で、その時点の全機能が入る。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

2. 自己解決（D-PH-31）: 遷移の計画は今の `ResourceState` のまま 1 つにし、Enhanced の Sync / Access / Layout は `ToEnhancedBarrier()` の表で `ResourceState` から引く。RenderGraph に Enhanced 専用の計画を足さない。理由: 方式の違いを RHI の表 1 か所に閉じ込められ、状態を足すときも表に 1 行足すだけで済む。
3. 自己解決（D-PH-31）: (c) の「本数」は、そのフレームで `CommandList` に実際に出したバリアの数（遷移とエイリアシングの合計）にし、Enhanced では前後の Sync / Access / Layout がすべて同じ遷移を出さない。理由: 方式による違いがそのまま本数に出て、数え方が 1 つの関数（`CountEmittedBarriers`）で済む。
4. 自己解決（D-PH-31）: 2 つの版の比較は、Runtime.exe の汎用の引数 `--compare-variants <設定>=<値A>,<値B>` で 1 回の実行の中で行い、`<設定>` は同じ名前の起動の引数（ここでは `--barrier-mode`）と同じ関数で当てる。Async Compute へのパス振り分け（FR-RG-08）と SER によるトレースの並べ替え（FR-GI-07-SER）も同じ引数を使う。理由: golden を使わない「2 つの版の比較」を 1 つの仕組みにまとめ、比べる設定を足すときは設定の名前を 1 つ登録するだけで済む。
5. 自己解決（D-PH-31）: GPU フレーム時間の比の閾値は、`Tests/tolerances.json` に `variant_frame_time_ratio`（暫定 1.05）として 1 か所に置き、FR-RG-08、FR-GI-07、FR-GI-07-SER も同じ行を使う。値は測って記録し、最後の人の確認で決める。理由: 暫定値を変えるときに 1 行を書き換えるだけで済み、変更履歴（40_検証 §3.9）にも残る。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

6. GPU フレーム時間は、新しい引数を作らず、「パスごとの GPU 時間」（FR-DBG-03）で作った `--pass-timings <出力>` で測る（NFR-07 の決めたこと 5）。`--compare-variants` と一緒に渡すと、設定ごとの `frame_ms`（最初の 120 フレームを捨てた残りの平均。§3.5 の測り方では `--frames 720`）と比を同じ JSON に書く。FR-RG-08、FR-GI-07-SER、FR-RND-08 も同じ形で使う。理由: 40_検証 §2 の注（NFR-07 は `--pass-timings` と同じ引数）に合い、実装済みの引数（impl/03 の `--pass-timings`）を広げるだけで済む。

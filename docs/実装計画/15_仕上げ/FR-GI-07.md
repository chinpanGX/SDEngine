# FR-GI-07 GI の Async Compute 実行

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2）、D-GI-08 の v3、D-RG-07、D-ENG-04、D-ENG-09、U-03、U-09、[40_検証](../../仕様書/品質/40_検証.md) §3.5、[coding-style](../../rules/coding-style.md) から作った。SER の部分は、任意の「SER によるトレースの並べ替え」（FR-GI-07-SER）に分けてある。キューの振り分け、待ち合わせ、比べ方、計測は「Async Compute へのパス振り分け」（FR-RG-08）で作ったもの（`SetQueue`、`PlanQueueSyncs`、`--compare-variants async-compute=off,on`、`L2 async-variants` と `L2 async-queues` の 2 行、`Tools/Test-FrameTimeRatio.ps1 -RequireOverlap`）を使う。SCGI のパスの名前は、impl/13 の時点のコードの `AddPass` に渡す名前に合わせる（`SurfaceCache::AddPasses` の `SurfaceCacheAllocate`、`SurfaceCacheSchedule`、`SurfaceCacheTrace`、`SurfaceCacheEvict`。`SurfaceCacheResolver::AddPasses` の `SurfaceCacheGatherSamples`、`SurfaceCacheResolve`、`SurfaceCacheATrous`、`SurfaceCacheTemporal`、`SurfaceCacheUpsample`）。

### 受け入れ条件（仕様書のまま）

01 の「PIX で前後を記録する」は、自前の計測での判定に替える（U-03-3）。Async Compute へのパス振り分け（FR-RG-08。[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md)）と同じテストで判定する（画像の一致、キューが Compute、2 つのキューの区間の重なり、フレーム時間の暫定値）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCache.cpp`（`SurfaceCache::AddPasses`。impl/13 の時点のコード。FR-GI-03 で作ったもの。変える） | — | 4 つのパスの `SetQueue(QueueType::Compute)` は FR-RG-08 で足す（キューの割り当ては FR-RG-08 の決めたことの 2 で決める）。この要件では、Render Graph が扱えるテクスチャ（GBuffer の深度と法線など）の読み書きを宣言で書く。キャッシュのバッファと TLAS は Render Graph の外で持ち、順序はキューの間の待ち合わせと、`SurfaceCache` の中の UAV バリアと遷移で守る（決めたこと 5） |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheFeature.h/.cpp`（変える） | `SurfaceCacheGIFeature`（C++ のクラス名。アセットの名前は `"SurfaceCacheGiFeature"`） | 4 つのパスの登録の順と、Resolve の流れ（`SurfaceCacheGatherSamples` から。グラフィックス）との依存を宣言でつなぐ。キャッシュの本体（フレームをまたいで持つバッファ）は Render Graph に取り込まず、`SurfaceCache` が持つ（Render Graph はテクスチャしか取り込めないため。決めたこと 5） |
| RenderPipeline | `RenderPipeline/RaytracingScene.h/.cpp`（「DXR 基盤とレイクエリ影」FR-GI-01 で作ったもの。確かめる） | — | TLAS の作り直しと BLAS の更新（「スキニングメッシュの BLAS 更新」FR-GI-06）は、グラフィックスのキューに残す。Trace（コンピュートのキュー）より前に終わることは、グラフィックスからコンピュートへの待ち合わせで守る（決めたこと 5） |
| シェーダ | `Runtime/Shaders/SurfaceCache/Allocate.hlsl`、`Runtime/Shaders/SurfaceCache/Schedule.hlsl`、`Runtime/Shaders/SurfaceCache/Trace.hlsl`、`Runtime/Shaders/SurfaceCache/Evict.hlsl`（FR-GI-03 で作ったもの） | `CSMain` | 中身は変えない。コンピュートのキューでも同じルートシグネチャで動くことを確かめる（ピクセルシェーダの可視性を使わない） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheQueueTests.cpp` | — | SCGI の Feature が組むパスの並びを、デバイス無しのグラフで確かめる（4 つが `Compute`、`SurfaceCacheGatherSamples` から後が `Graphics`、キューをまたぐ依存に待ち合わせが入る） |
| テスト | `Tests/RunTests.bat` の `L2 async-variants`、`L2 async-queues`（FR-RG-08 で作ったもの）。フレーム時間と重なりは、まとまりの終わりに Release で回す `Tools/Test-FrameTimeRatio.ps1 -RequireOverlap`（D-TST-24） | — | 同じ判定を使う。`Test-RenderGraphQueues.ps1` に渡すパスの名前に、SCGI の 4 つを入れておく（FR-RG-08 で入れてあれば変えない） |

- FR-RG-08 で SCGI の振り分けまで済むので、FR-RG-08 と同じテストの結果で、両方の状態を同時に「検証済み」にする。まとまりの表の補足の欄に、FR-RG-08 と同じテストで判定したことを書く（決めたことの 1）。
- この要件で足す中身は、SCGI のパスの宣言の詰めと、それを確かめる CPU テストだけ。

### 手順

1. `SurfaceCacheQueueTests` を先に書く（下の 1、2）。FR-RG-08 の時点で通るなら、そのまま次へ進む。
2. SCGI の 4 つのパスの読み書きの宣言（テクスチャ）を見直す。キャッシュの本体と TLAS は Render Graph の外のまま、キューの間の待ち合わせで順序を守る（決めたこと 5）。
3. `RunTests.bat` に `L2 async-variants-cornell`（`--scene test_cornell_box --compare-variants async-compute=off,on --debug-layer --gpu-validation`）を足し、Sponza が無い環境でも差が範囲内であることを確かめる（補助。決めたこと 4）。
4. 要件の動作検証は、Debug で、関係するプロジェクトのビルドと、受け入れ条件のテストだけを回す（D-PH-50）。全体の `RunTests.bat` と、Release でのフレーム時間と重なり（D-TST-24）は、まとまりの終わりに回す。結果は報告し、両方の要件の状態は進める役が書く（D-PH-62）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheQueueTests.cpp
TEST_CASE("surface cache update passes run on the compute queue and resolve stays on graphics")
{
    using namespace SDEngine::RenderGraph;
    RenderGraph graph;
    Tests::BuildSurfaceCacheGraph(graph);   // GBuffer → SCGI の 4 つ → Resolve → Lighting（SurfaceCacheGIFeature の登録をデバイス無しで呼ぶ）
    graph.Compile();
    const RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
    for (const char* name : {"SurfaceCacheAllocate", "SurfaceCacheSchedule", "SurfaceCacheTrace", "SurfaceCacheEvict"})
    {
        CHECK(FindPass(snapshot, name).queue == QueueType::Compute);
    }
    CHECK(FindPass(snapshot, "SurfaceCacheGatherSamples").queue == QueueType::Graphics);
    CHECK(FindPass(snapshot, "SurfaceCacheResolve").queue == QueueType::Graphics);
}

TEST_CASE("surface cache passes have a wait before allocate and a signal before gather samples")
{
    // compiled.queue_syncs に、GBuffer（Graphics）→ Allocate（Compute）の組と、Evict（Compute）→ GatherSamples（Graphics）の組があり、
    // Compute の 4 つの間には待ち合わせが無いことを確かめる
}

TEST_CASE("the persistent surface cache stays outside the graph")
{
    // キャッシュのバッファが Render Graph に取り込まれておらず（決めたこと 5）、
    // コンピュートの 4 つのパスの前後に、キューをまたぐ待ち合わせがあることを確かめる
}
```

- パスの名前は、FR-GI-03 と FR-GI-04 で `AddPass` に渡した名前に合わせる。`FindPass` は FR-RG-06 のテストの関数を使う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 画像の一致 | FR-RG-08 の (a)（`L2 async-variants`。Async 版と同期版の画像の差が画像テストの行の範囲内） | `Build/test-results.txt` の行 |
| キューが Compute | FR-RG-08 の (b)（`L2 async-queues`）と `SurfaceCacheQueueTests`（L1）。SCGI のキャッシュの更新の 4 つのパスのキューが Compute | `Build/test-results.txt`、doctest の結果 |
| 2 つのキューの区間の重なり | FR-RG-08 の暫定の方法（`GetClockCalibration`。できなければ外して記録）。Trace の区間がグラフィックスのパスの区間と重なる。まとまりの終わりに Release で回す（D-TST-24） | `Build/perf/async.json` |
| フレーム時間の暫定値 | FR-RG-08 と同じ（同期版の 105% 以下。`variant_frame_time_ratio`。値を報告する）。まとまりの終わりに Release で専用のスクリプトを回す（D-TST-24）。105% は暫定値。置き場は `docs/仕様書/実装で確定すること.md`（D-DOC-126）。暫定の許容値での FAIL は記録し、まとまりはマージしてよい（D-TST-25） | `Build/perf/async.json` |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11。まとまりの終わりに Release で専用のスクリプトを回す。D-TST-24） | `Build/test-log.txt`、スクリプトの出力 |

### 先に要るもの

- Async Compute へのパス振り分け（FR-RG-08）
- SCGI のキャッシュ本体（FR-GI-03）、SCGI の Resolve とライティング合成（FR-GI-04）、スキニングメッシュの BLAS 更新（FR-GI-06）

### 実装で確かめること

- Trace が `RayQuery` で TLAS を読むとき、コンピュートのキューで TLAS の状態（`RAYTRACING_ACCELERATION_STRUCTURE`）の扱いに Debug Layer の警告が出ないか。
- 重なりが小さいとき、Trace のディスパッチの大きさ（Quality のプリセット。FR-GI-04）で重なりがどう変わるか（値を記録するだけで、プリセットは変えない）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. FR-RG-08 を作り終えた時点でこの要件の中身も済むので、FR-RG-08 と同じテストの結果で、両方の状態を同時に「検証済み」にする。補足の欄に、同じテストで判定したことを書く。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

2. 自己解決（D-PH-31）: SCGI の 4 つのパスの間の順番は、読み書きの宣言（依存）だけで決め、`SurfaceCacheGIFeature` の登録の順に頼らない。確かめるのは `SurfaceCacheQueueTests`（CPU）。理由: キューを分けても全部グラフィックスに戻しても同じ順番になり、パスを足すときも宣言を書くだけで済む。
3. 自己解決（D-PH-31）: フレームをまたいで持つキャッシュの本体は、Render Graph に取り込んだリソースとし、フレームの終わりの状態を `UnorderedAccess` にそろえる。理由: 次のフレームの Allocate がコンピュートのキューで遷移なしに読め、キューをまたぐ遷移がグラフィックスの側だけで済む（FR-RG-08 の決めたこと 4）。
4. 自己解決（D-PH-31）: Sponza が無い環境でも振り分けの崩れに気付けるよう、`test_cornell_box` で `--compare-variants async-compute=off,on` を回す行（`L2 async-variants-cornell`。画像テストの行で PASS / FAIL を出す）を足す。受け入れ条件の判定は FR-RG-08 の `test_sponza` の行で行い、この行は Sponza が無いときの補助にする。理由: Git に入っているシーンで毎回確かめられ、比べ方は同じ引数のままで済む。

### 決めたこと（2026-12-04。利用者の答え）

5. 決めたこと 2 のうちキャッシュのバッファと TLAS の宣言と、決めたこと 3 を、この項で置き換える。キャッシュの本体（フレームをまたいで持つバッファ）と TLAS は Render Graph に取り込まず、`SurfaceCache` が持つ。4 つのパスとグラフィックスの間の順序は、キューの間の待ち合わせ（GatherSamples の前と Evict の後）と、`SurfaceCache` の中の UAV バリアと遷移で守る。理由: Render Graph はテクスチャしか取り込めず（バッファの取り込み、バリア、`final_state` が無い）、RHI にレイトレーシングの加速構造の状態も無い。広げるのはこの要件の範囲を超えるため、計画を今の方式に合わせる（利用者の選択「計画を今の方式に直す」）。

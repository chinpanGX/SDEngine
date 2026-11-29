# FR-GI-03 SCGI のキャッシュ本体

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2、§3.1、§3.5）、D-GI-01〜06、D-GI-08 の v1、D-RND-01 のパス 6、D-RG-05、D-RND-06（SH9 は Distance Fallback に使う）、D-VOL-02、D-VOL-10、D-TST-04、D-TST-11、D-ENG-52、[coding-style](../../rules/coding-style.md) から作った。オーバーライドの書き方は「Volume のコア」（FR-VOL-01。`VolumeComponent`、`SDENGINE_VOLUME_COMPONENT`）、RenderFeature の自己登録は `ToonRenderFeature`（FR-TOON-03）、SH9 は `Sh9Coefficients`、`EvaluateSh9Irradiance`（FR-RND-05）、TLAS とインスタンスの表は FR-GI-01 の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

1. CPU テスト: キーとハッシュ（D-GI-06 の共通ヘッダを C++ でコンパイルして確かめる）。
2. 読み戻しテスト: Cornell Box で、赤い壁の近くの床パッチの R/G ≥ 1.2（D-TST-04）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| 共通ヘッダ（C++ と HLSL） | `Runtime/Shaders/SurfaceCache/SurfaceCacheKey.h` | `MakePatchKey()`、`DecodePatchKey()`、`HashPatchKey()`、`SelectNormalOctant()`、`SelectClipmapLevel()`、`PatchKey32x2` | 64bit キー（クリップマップの段、セルの整数座標、法線方向 8 方向）とハッシュ関数（決めたこと 3）。`.hlsli` と C++ の両方でコンパイルできるように書く（D-GI-06。HLSL の `uint64_t` と C++ の `std::uint64_t` を型の別名で合わせる）。64bit アトミックが無い GPU のための 32bit キー 2 本の形（`PatchKey32x2`）も持つ（D-GI-02） |
| 共通ヘッダ（C++ と HLSL） | `Runtime/Shaders/SurfaceCache/SurfaceCacheTypes.h` | `PatchEntry` | 40 bytes のパッチ（D-GI-02。中身は決めたこと 4）。C++ 側で `static_assert(sizeof(PatchEntry) == 40)` |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCache.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCache`、`SurfaceCacheLayout` | ハッシュ表（オープンアドレス法、容量 2^18〜2^20。D-GI-02）とパッチのバッファ（`RWStructuredBuffer<PatchEntry>`）、空きと使用数のカウンタ、カメラに追従するクリップマップ（Size 64 m、4 段、セル 0.25 / 0.5 / 1 / 2 m。D-GI-03）。容量を変えたときは作り直す。毎フレームの確保はしない（NFR-11） |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheFeature.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheGIFeature` | RenderFeature。ON / OFF だけで設定を持たない（D-GI-05）。`ToonRenderFeature` と同じく自己登録し、Render Pipeline Asset の Renderer Features の一覧に「Surface Cache GI」として並ぶ（FR-INS-09 の S-10 の注）。パス 6 を RenderGraph に足す（D-RG-05）。Volume のオーバーライドの値を毎フレーム読む |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheGlobalIllumination` | Volume のオーバーライド（`VolumeComponent` の派生。`SDENGINE_VOLUME_COMPONENT` で自己登録し、カテゴリは Lighting。D-VOL-10）。この要件では State、Size、Sample Count、Temporal Smoothing、Distance Fallback の 5 項目を持つ。残りの 4 項目は FR-GI-05 で足す（決めたことの 1）。型と既定値は決めたこと 8 |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheAllocatePass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheAllocatePass` | GBuffer の画素（半解像度。決めたこと 5）から、位置と法線のキーを作ってハッシュ表に入れる（無ければ確保）。見えたフレームの番号を書く |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheSchedulePass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheSchedulePass` | このフレームに見えたパッチのうち、最後に Trace したフレームが古い順に、上限（決めたこと 6）まで Trace の一覧に入れる |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheTracePass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheTracePass` | 一覧のパッチから、法線の半球に余弦に比例して Sample Count 本のレイを `RayQuery` で飛ばす（D-GI-01）。当たった面の直接光（太陽は `TraceShadowRay`、FR-GI-01）と、当たった先のパッチの放射照度 × アルベド / π を足して無限バウンスにする。外れたレイは SH9 の空（D-RND-06）。推定は E ≈ π × ΣL / N、蓄積は α = max(1 / (n + 1), 1 − TemporalSmoothing) の EMA（D-GI-04）。Distance Fallback は決めたこと 7 |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheEvictPass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheEvictPass` | 決まったフレーム数見えなかったパッチを消す（墓石を置く。決めたこと 6） |
| シェーダ | `Runtime/Shaders/SurfaceCache/SurfaceCacheCommon.hlsli` | `FindPatch()`、`FindOrAllocatePatch()` | ハッシュ表の探索（線形探索。決めたこと 3）。Trace と Resolve（FR-GI-04）が使う |
| シェーダ | `Runtime/Shaders/SurfaceCache/Allocate.hlsl`、`Runtime/Shaders/SurfaceCache/Schedule.hlsl`、`Runtime/Shaders/SurfaceCache/Trace.hlsl`、`Runtime/Shaders/SurfaceCache/Evict.hlsl` | `CSMain` | 上の 4 つのパスのコンピュート（置き場所は D-ENG-52） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheKeyTests.cpp` | — | 受け入れ条件 1。共通ヘッダを C++ で include して、キーの往復、近いセルや別の法線や別の段で衝突しないこと、ハッシュの分布、32bit キー 2 本の形が 64bit と同じ値を表すことを確かめる |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheReadbackTests.cpp` | — | 受け入れ条件 2。`test_cornell_box`（FR-GI-02 で作った）を 64 フレーム回し、パッチのバッファを読み戻して、赤い壁の近くの床パッチの R/G を求める（値を測る L2 なので doctest の GPU のテスト。D-TST-11） |

- シェーダは `Runtime/Shaders/` に置く（D-ENG-52）。共通ヘッダ（`.h`）は C++ からも include するので、RenderPipeline と Runtime.Tests のインクルードパスに `Runtime/Shaders/` を通す（FR-RND-04 の `Shadows.hlsli` と違い、C++ から読むのはこの 2 つだけ）。
- RenderGraph の `AddPass` に渡すパスの名前は `SurfaceCacheAllocate`、`SurfaceCacheSchedule`、`SurfaceCacheTrace`、`SurfaceCacheEvict`（GI の Async Compute 実行（FR-GI-07）のテストと、パスごとの GPU 時間（FR-DBG-03）がこの名前で引く）。
- 許容値は `Tests/tolerances.json` に `scgi_color_bleeding_red_over_green`（1.2。D-TST-04 の行）を足す。

### 手順

1. `SurfaceCacheKey.h` と `SurfaceCacheTypes.h` を作り、`SurfaceCacheKeyTests`（下の 1、2）を先に書いて通す。
2. `SurfaceCacheGlobalIllumination` の 5 項目を作り、型情報と C# の生成物を作り直す。
3. `SurfaceCache` と `SurfaceCacheGIFeature` を作り、Renderer Features の一覧に並ぶことを FR-INS-09 の UI 自動化のテストの期待に足す。
4. Allocate と Evict を作り、使用数のカウンタを読み戻して、カメラを動かさないとき使用数が一定になることを確かめる。
5. Schedule と Trace を作る（まず直接光だけ、次に当たった先のパッチを読む無限バウンス、最後に Distance Fallback）。
6. `SurfaceCacheReadbackTests`（下の 3）を通し、R/G の値を記録する。
7. `--count-allocations` で毎フレームのヒープ確保が 0 であることを確かめる。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheKeyTests.cpp
#include "SurfaceCache/SurfaceCacheKey.h"  // Runtime/Shaders/ を通してある

TEST_CASE("patch keys round-trip level, cell and normal octant")  // 受け入れ条件 1
{
    for (uint32_t level = 0; level < 4; ++level)
    {
        for (uint32_t octant = 0; octant < 8; ++octant)
        {
            const SDEngine::Int3 cell{-131072 + 7, 5, 131071 - 3};  // 19bit の符号付きの端に近い値
            const uint64_t key = MakePatchKey(level, cell, octant);
            const PatchKeyParts parts = DecodePatchKey(key);
            CHECK(parts.level == level);
            CHECK(parts.cell == cell);
            CHECK(parts.octant == octant);
        }
    }
}

TEST_CASE("neighbouring cells, octants and levels never share a key and spread over the table")
{
    // 64 × 64 × 64 のセル × 8 方向 × 4 段のキーがすべて違う。
    // 容量 2^18 の表に 2^17 個入れたとき、バケットごとの数の最大が 8 以下、線形探索の平均の長さが 2 以下
}

TEST_CASE("two 32-bit halves encode the same key as the 64-bit form")
{
    const uint64_t key = MakePatchKey(2, {10, -3, 40}, 5);
    const PatchKey32x2 split = SplitPatchKey(key);
    CHECK(JoinPatchKey(split) == key);
    CHECK(HashPatchKey(key) == HashPatchKey32x2(split));
}

// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheReadbackTests.cpp
TEST_CASE("Cornell box floor patches near the red wall have R/G of at least 1.2")  // 受け入れ条件 2
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = LoadTestScene("test_cornell_box");
    const std::vector<PatchEntry> patches = RunSurfaceCacheAndReadBack(gpu, scene, {.frames = 64});
    const CornellBoxBounds box = GetCornellBoxBounds(scene);  // 壁の位置はシーンから読む
    const float min_cell = 0.25f;
    SDEngine::Float3 sum{};
    uint32_t count = 0;
    for (const PatchEntry& patch : patches)
    {
        const PatchKeyParts parts = DecodePatchKey(patch.key);
        if (parts.octant != kOctantUp || !IsOnFloor(box, parts) || DistanceToRedWall(box, parts) > min_cell)
        {
            continue;
        }
        sum += patch.irradiance;
        ++count;
    }
    REQUIRE(count > 0);
    const float red_over_green = sum.x / sum.y;
    LogInfo("cornell box red/green near the red wall: {:.3f} ({} patches)", red_over_green, count);
    CHECK(red_over_green >= GetTolerance("scgi_color_bleeding_red_over_green"));  // 1.2
    CHECK(gpu.GetDebugMessageCount() == 0);
}
```

- `kOctantUp` は、床の法線（+Y）が入る 8 方向のうちの方向。法線がちょうど軸に乗るときの 8 方向の選び方は、`SelectNormalOctant()` の決まり（決めたこと 3）に従う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. キーとハッシュの CPU テスト | `SurfaceCacheKeyTests`（L1） | `Build/test-results.txt` の該当行 |
| 2. 赤い壁の近くの床パッチの R/G ≥ 1.2 | `SurfaceCacheReadbackTests`（GPU で回して読み戻す）。「近く」は、赤い壁から 1 セル（最小セルの大きさ）以内にある、上向きの法線方向の床パッチとし、その平均の R/G を求める。範囲はテストの中に定数で書き、結果に記録する | `Build/test-results.txt` の該当行と、`Build/test-log.txt` の R/G の値 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`、GPU-Based Validation | `Build/test-log.txt` |
| （D-TST-12）前のテストシーンの候補画像 | この要件では Resolve と合成（FR-GI-04）が無く、画面に出ないので、前の候補は変わらない。Renderer Features の既定の一覧に「Surface Cache GI」を入れない（追加するまで無効）ことで、前のシーンを切る（扱い (1)） | `Build/test-results.txt` の L2 の行が候補のまま PASS |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

### 先に要るもの

- DXR 基盤とレイクエリ影（FR-GI-01）、リファレンス・パストレーサ（FR-GI-02。先に正解を作る。D-GI-07。`test_cornell_box`）
- Volume のコア（FR-VOL-01）
- 大気散乱の空と環境光（FR-RND-05。SH9 を Distance Fallback に使う）
- Deferred 描画の骨格（FR-RND-01。GBuffer）
- Render Pipeline Asset の Inspector（FR-INS-09。Renderer Features の一覧）
- テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- 開発機で 64bit の `InterlockedCompareExchange64`（SM 6.6。`D3D12_FEATURE_DATA_D3D12_OPTIONS9` の `AtomicInt64OnTypedResourceSupported` など）が使えるか。使えないときは 32bit キー 2 本の形でコンパイルする（決めたこと 3）。
- 64 フレームで R/G が落ち着くか（フレームごとの R/G をログに出して見る）。落ち着かないときは、フレーム数をテストの定数で増やし、値を記録する。
- パッチの確保が同じフレームの中で競合したとき（同じキーを 2 つのスレッドが入れる）に、パッチが 2 つにならないか。
- Trace の時間（`test_sponza` の 1080p、Medium の値）。NFR-07 の予算は FR-GI-04 のあとにまとめて測る。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. オーバーライドは、この要件で State、Size、Sample Count、Temporal Smoothing、Distance Fallback の 5 項目で作り、残りを「SCGI オーバーライドの項目」（FR-GI-05）で足して 9 項目にそろえる。
2. 受け入れ条件 2 の「赤い壁の近くの床パッチ」は、赤い壁から 1 セル（最小セルの大きさ）以内にある、上向きの法線方向の床パッチの平均の R/G とする。範囲をテストの中に定数で書き、結果に記録する。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: キーの並びは、下位から法線の 8 方向 3bit（ワールドの軸から固定の回転で傾けた 3 本の軸 (2, 2, −1) / 3、(2, −1, 2) / 3、(−1, 2, 2) / 3 への射影の符号。0 はプラスに入れる。D-GI-14 で、符号をワールドの x、y、z から取る分け方を置き換えた）、段 2bit、セルの x、y、z の符号付きの整数 各 19bit（合わせて 62bit）。ハッシュは 64bit の MurmurHash3 の最後の混ぜ（fmix64）を容量で割った余り（容量は 2 のべき乗なのでマスク）。衝突は線形探索で、探す長さの上限は 暫定値 32（超えたら確保をあきらめ、そのフレームは Distance Fallback の値を使う）。32bit キー 2 本の形は、上位と下位に分けて同じ fmix64 を通す。理由: 並びとハッシュが共通ヘッダの数行にまとまり、変えるときも CPU のテストで確かめられる。
4. 自己解決（D-PH-31）: `PatchEntry`（40 bytes）は、キー（8）、放射照度 RGB（float × 3 = 12）、蓄積したサンプル数 n（4）、最後に見えたフレーム（4）、最後に Trace したフレーム（4）、確保したフレーム（4。Patch Age の表示に使う。FR-DBG-11）、予備（4）。理由: GI デバッグパネルが要る値を最初から持ち、予備の 4 bytes で 1 つ足せる。
5. 自己解決（D-PH-31）: Allocate は、GBuffer を半解像度（2 × 2 の左上の画素）で読み、画素ごとに 1 つのパッチを確保する。段は、カメラからの距離で `SelectClipmapLevel()`（各段の範囲は Size / 2^(3 − 段) の立方体。Size に何を入れるかは決めたこと 9）で選ぶ。理由: 見えている面だけを確保でき、間引きの割合は Allocate の 1 つの定数で変えられる。
6. 自己解決（D-PH-31）: Schedule の上限は、FR-GI-05 で Patch Budget ができるまで 暫定値 16384（`kDefaultPatchBudget`）。Evict は、暫定値 120 フレーム見えなかったパッチを消す（`kEvictAfterFrames`）。どちらも値を記録し、最後の人の確認で決める。理由: FR-GI-05 で Patch Budget を足すときは、この定数をオーバーライドの値に置き換えるだけで済む。
7. 自己解決（D-PH-31）: Distance Fallback が有効なとき、Trace のレイがクリップマップの外（一番粗い段の立方体の外）に出たら、そこで止めて SH9 の空の放射照度を使う。無効なときは、外れたレイだけが SH9 を使い、当たったのに先のパッチが無いときは当たった面の直接光だけを足す。理由: 「外側を SH9 で補う」意味が 1 つの分かれ目にまとまり、Unity の挙動を確かめて変えるときもこの分かれ目だけを直せばよい。
8. 自己解決（D-PH-31）: 5 項目の型と既定値は、暫定で State = Enum（Disabled / Enabled。既定 Enabled）、Size = MinFloat（最小 1 m、既定 64 m）、Sample Count = ClampedFloat（1〜16、既定 2。使うときに整数に丸める）、Temporal Smoothing = ClampedFloat（0〜1、既定 0.9）、Distance Fallback = Bool（既定 false）。D-VOL-02 の 9 型に整数が無いので、Sample Count は ClampedFloat にする。FR-GI-05 では Unity 6.7 の値を調べず、この値と FR-GI-05 の決めたこと 4 の値で進める（FR-GI-05 の決めたこと 10）。理由: 新しい型を足さずに作れ、置き換えはオーバーライドの宣言の数行で済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

9. クリップマップの Size には、パスが使う値の Size を入れる。この要件では Quality がまだ無いので、オーバーライドの Size の欄（既定 64 m）。「SCGI の Resolve とライティング合成」（FR-GI-04）からは Quality プリセットの Size（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §3.5 の表。Low 128 m、Medium と High 64 m）、FR-GI-05 からは `ResolveSurfaceCacheSettings()` の Size（Custom のときだけ欄の値）。最小セル（段 0 のセル）は、どの Quality でも Size / 256 で、段ごとにセルを 2 倍にする（段 0 の範囲 Size / 8 に 32 セル）。Size 64 m では D-GI-03 の 0.25 / 0.5 / 1 / 2 m と、範囲 8 / 16 / 32 / 64 m になる。理由: 最小セルを求める式が FR-GI-05 の決めたこと 6 の 1 つにそろい、§3.5 の最小セルの値（Low 0.5 m）も Size から同じ式で出る。

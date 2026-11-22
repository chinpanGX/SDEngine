# FR-RG-04 トランジェントリソースのメモリ共有

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2、§3.1）、[40_検証](../../仕様書/品質/40_検証.md) §3.7（画像テストの行、2 枚のキャプチャ同士の行）、決定記録、規約から作った。FR-RG-01〜03 と、FR-RHI-03 の `MemoryAllocator`（D3D12MA）の上に作る。

### 受け入れ条件（仕様書のまま）

1. 割り当てが寿命と矛盾しないことを CPU テストで確かめる。
2. 画像テストが一致する。

あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/RenderGraphCompiler.h/.cpp`（足す） | `SDEngine::RenderGraph::Detail::ComputeLifetimes()` | `Create` したリソース（トランジェント）ごとに、実行の一覧の中で最初に使うパスと最後に使うパスの番号を求める。カリングされたパス（FR-RG-03）は数えない。GPU を使わない |
| RenderGraph | `RenderGraph/TransientAllocator.h/.cpp` | `SDEngine::RenderGraph::Detail::AssignTransientMemory(std::span<const TransientRequest>)` | 大きさ、揃え、寿命を受け取り、ヒープの中のオフセットと、ヒープ全体の大きさを返す（`TransientLayout`）。寿命が重なるリソースどうしは、メモリの範囲を重ねない。大きい順に、空いている所へ詰める。GPU を使わない |
| RenderGraph | `RenderGraph/RenderGraph.cpp`（変える） | `Compile()` | `ComputeLifetimes()` を呼び、寿命を `CompiledGraph` に入れる（CPU だけ。FR-RG-01 の決めたこと） |
| RenderGraph | `RenderGraph/TransientResourcePool.h/.cpp`（変える） | `TransientResourcePool` | リソースの大きさと揃えは `GetResourceAllocationInfo` で取り、`AssignTransientMemory()` で決めたオフセットに、D3D12MA で確保したヒープの Placed Resource として作る（D-RG-03。FR-RG-01 のコミットされたリソースを置き換える）。`SetAliasingEnabled(bool)`（エイリアスなしは、リソースごとに別の範囲を割り当てる）、`GetPlacement(handle)`（ヒープとオフセット。テスト用）、`GetAliasingSavingsBytes()`（トランジェントの大きさの合計 − ヒープの大きさ。配置を作り直したときに 1 回計算して覚える。GPU メモリ表示 FR-DBG-05 が使う） |
| RenderGraph | `RenderGraph/RenderGraph.cpp`（変える） | `Execute()` | 同じメモリを前に使っていたリソースから切り替わる所に、エイリアスのバリアを出し、描画先と深度は最初に使う前にクリアか `DiscardResource` で中身を決める |
| RenderHardwareInterface | `RenderHardwareInterface/MemoryAllocator.h/.cpp`（足す） | `AllocateHeapMemory()`、`CreatePlacedTexture()` | ヒープのメモリだけを確保し、その中の決まったオフセットにテクスチャを作る（D3D12MA の `AllocateMemory` と `CreateAliasingResource` の案） |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `AliasingBarrier(before, after)`、`DiscardResource()` | エイリアスのバリアと、中身を捨てる命令 |
| テスト | `Tests/Runtime.Tests/RenderGraph/AliasingGpuTests.cpp` | 4 パスのグラフ | 寿命の重ならない中間テクスチャを持つ 4 パス: A を描く → B = 1 - A → C に B を写す → 出力へ C を写す。A と C の寿命が重ならないので同じメモリを使う。このグラフはこのテストの中だけで組む。`test_render_graph`（FR-RG-01）は仕様書（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) の FR-RG-01、[40_検証](../../仕様書/品質/40_検証.md) §3.8）のとおり 3 パスのまま変えない |
| テスト用データ | `Tests/tolerances.json`（足す） | `capture_pair.mean_absolute_error`、`capture_pair.max_error` | 40_検証 §3.7 の「画像テスト（2 枚のキャプチャ同士）」の行（≤ 1/255 / ≤ 8/255）。単位は `"1/255"`（FR-TST-01 の形）。足したら §3.9 に行を足す（下の注） |

- ヒープと Placed Resource は、グラフの構成（リソースの大きさと寿命）が変わったときだけ作り直し、毎フレームは使い回す（D-ENG-37）。
- エイリアスを使わない形（リソースごとに別のメモリ）にも切り替えられるようにする（`TransientResourcePool::SetAliasingEnabled(bool)`）。エイリアスなしで描いた画像との比較に使う。

### 手順

1. `ComputeLifetimes` と `AssignTransientMemory` のテスト（下の 1〜3、GPU を使わない）を書き、スタブで失敗を確かめてから作る。
2. `MemoryAllocator` にヒープのメモリと Placed Resource の作成を足す。
3. `TransientResourcePool` を Placed Resource に替え、`Execute()` にエイリアスのバリアと、最初の使用の前のクリアか `DiscardResource` を足す。
4. `Tests/tolerances.json` に `capture_pair.*` の 2 行を足す。順番は FR-TST-05 のとおり: 40_検証 §3.7 の行（「画像テスト（2 枚のキャプチャ同士）」。すでにある）を確かめる → §3.9 の表の最後に行（日付、対象「`capture_pair` の 2 行を足した」、変更内容、理由「FR-RG-04」、足したあとの `tolerances.json` の SHA-256）を足す → `tolerances.json` を直す。`TolerancesHashTests`（`Tests/Runtime.Tests/Common/TolerancesHashTests.cpp`）が通ることを確かめる。
5. 寿命の重ならないリソースを含むグラフ（上の 4 パス。下の `AliasingGpuTests`）を、エイリアスあり・なしで描いて比べる。
6. `test_render_graph`（3 パスのまま）を、Placed Resource に替えた経路で `RunTests.bat` の L2 で描き、FR-RG-01 で作った候補と比べる（`--compare`、`--gpu-validation --debug-layer`。FR-TST-01）。候補は書き換えない。
7. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/RenderGraph/`）

```cpp
// RenderGraph/TransientAllocatorTests.cpp（GPU を使わない。受け入れ条件 1）
namespace
{
    // 寿命が重なる 2 つのリソースは、メモリの範囲が重ならない（すべての組で確かめる）
    void CheckConsistent(std::span<const SDEngine::RenderGraph::TransientRequest> requests,
                         const SDEngine::RenderGraph::TransientLayout& layout)
    {
        for (const auto& [i, a] : std::views::enumerate(requests))
        {
            for (const auto& [j, b] : std::views::enumerate(requests))
            {
                if (i >= j || !LifetimesOverlap(a, b))
                {
                    continue;
                }
                CHECK_FALSE(RangesOverlap(layout.offsets[i], a.size, layout.offsets[j], b.size));
            }
            CHECK(layout.offsets[i] % a.alignment == 0);
            CHECK(layout.offsets[i] + a.size <= layout.heap_size);
        }
    }
}

TEST_CASE("resources whose lifetimes overlap never share memory")
{
    // 寿命と大きさを変えた 8 個の要求で CheckConsistent
}

TEST_CASE("resources whose lifetimes do not overlap share memory")
{
    // 寿命 [0,1] と [2,3] の同じ大きさの 2 つは、ヒープの大きさが 1 つ分になる
}

TEST_CASE("lifetimes are computed from the execution list, ignoring culled passes")
{
    // ComputeLifetimes: 最初と最後に使うパスの番号。カリングされたパスでの使用は数えない
}

// RenderGraph/AliasingGpuTests.cpp（GPU。受け入れ条件 2 のうち、エイリアスなしの画像との比較）
TEST_CASE("aliasing on and off produce the same image")
{
    // 上の 4 パス（A と C が同じメモリ）を、pool.SetAliasingEnabled(true) と (false) で描いて読み戻す。
    // A と C の pool.GetPlacement() のヒープとオフセットが同じであることを確かめてから比べる。
    const auto result = SDEngine::CompareImages(with_aliasing, without_aliasing, WIDTH, HEIGHT);  // FR-TST-01。誤差は 0〜1
    // tolerances.json の値は 1/255 を単位にした数（Common/Tolerances.h）なので、誤差を 255 倍して比べる
    const double mean_tolerance = SDEngine::Tests::GetTolerance("capture_pair.mean_absolute_error");
    const double max_tolerance = SDEngine::Tests::GetTolerance("capture_pair.max_error");
    MESSAGE("aliasing on/off max error: " << result.max_error * 255.0 << "/255");
    CHECK(result.mean_absolute_error * 255.0 <= mean_tolerance);  // 40_検証 §3.7 の「2 枚のキャプチャ同士」の行
    CHECK(result.max_error * 255.0 <= max_tolerance);
    // 4 パスの最後の画像は、FR-RG-01 の 3 パスと同じ（中間の写しを足しただけ）。3 パスで描いて読み戻した画像とも同じ行で比べる
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 割り当てが寿命と矛盾しない（CPU テスト） | `TransientAllocatorTests`（GPU を使わない） | doctest の結果（`Build/test-log.txt`） |
| 2. 画像テストが一致する | (a) Placed Resource の経路で描いた `test_render_graph`（3 パスのまま）を `RunTests.bat` の L2 で、ヘッドレス実行と画像比較 CLI（FR-TST-01）で描き、FR-RG-01 の候補と比べる（画像テストの行。GPU-Based Validation を有効にする）。(b) `AliasingGpuTests` で、メモリを実際に共有する 4 パスを、エイリアスなしで描いた画像と、3 パスで描いた画像と比べる（2 枚のキャプチャ同士の行） | `Build/test-results.txt` の L2 の行、doctest の結果と「aliasing on/off max error」の行 |
| 許容値の記録（FR-TST-05） | `TolerancesHashTests` | doctest の結果、40_検証 §3.9 の足した行 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- `Tests/tolerances.json` に「2 枚のキャプチャ同士」の行がまだ無ければ、[40_検証](../../仕様書/品質/40_検証.md) §3.7 の値（≤ 1/255 / ≤ 8/255）を写して足す（FR-TST-01 が作ったファイルの形: 名前ごとに `value`、`unit`、`description`、`source`）。`tolerances.json` を変えたら、同じコミットで §3.9 に行とハッシュを足す（手順 4。足さないと `TolerancesHashTests` が FAIL）。

### 実装で確かめること

- 基準機（RTX Spark N1X）の Resource Heap Tier。Tier 2 なら、描画先とそれ以外のテクスチャを同じヒープに置ける。Tier 1 なら、ヒープを種類ごとに分ける。
- エイリアスで切り替わった直後のリソースを、クリアか `DiscardResource` なしで読むと、Debug Layer か GPU-Based Validation が警告するか（警告を消すために抑制しない。NFR-02）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 受け入れ条件 2 は、候補との比較（画像テストの行）に加えて、エイリアスなしで描いた画像との比較（2 枚のキャプチャ同士の行）も行う。
- （2026-11-23 に直した）`test_render_graph` は仕様書（11_RenderGraph の FR-RG-01、40_検証 §3.8）のとおり 3 パスのまま変えない。メモリを実際に共有する 4 パスのグラフは `AliasingGpuTests` の中だけで組む（前に書いた「`test_render_graph` を 4 パスに広げる」は取りやめた。仕様書を変えずに済むため）。L2 の画像テストは、3 パスを Placed Resource の経路で描き、FR-RG-01 の候補と比べる。
- （2026-11-23）Placed Resource とエイリアスの切り替え、配置の問い合わせ、減った量は、デバイスを持つ `TransientResourcePool`（FR-RG-01 の決めたこと）に置く。`RenderGraph` の `Compile()` は寿命までを CPU で求める。
- （2026-11-23）2 枚のキャプチャ同士の許容値は `tolerances.json` の `capture_pair.mean_absolute_error`、`capture_pair.max_error`（単位 1/255）で引き、`CompareImages` の 0〜1 の誤差を 255 倍して比べる。

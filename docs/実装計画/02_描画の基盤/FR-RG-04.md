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
| RenderGraph | `RenderGraph/RenderGraph.cpp`（変える） | `Compile()`、`Execute()` | リソースの大きさと揃えは `GetResourceAllocationInfo` で取り、D3D12MA で確保したヒープに Placed Resource として作る（D-RG-03）。同じメモリを前に使っていたリソースから切り替わる所に、エイリアスのバリアを出し、描画先と深度は最初に使う前にクリアか `DiscardResource` で中身を決める |
| RenderHardwareInterface | `RenderHardwareInterface/MemoryAllocator.h/.cpp`（足す） | `AllocateHeapMemory()`、`CreatePlacedTexture()` | ヒープのメモリだけを確保し、その中の決まったオフセットにテクスチャを作る（D3D12MA の `AllocateMemory` と `CreateAliasingResource` の案） |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `AliasingBarrier(before, after)`、`DiscardResource()` | エイリアスのバリアと、中身を捨てる命令 |
| Runtime.exe | `Runtime/Runtime/TestScenes.cpp`（変える） | `test_render_graph` | FR-RG-01 の 3 パスを、寿命の重ならない中間テクスチャを持つ 4 パスに広げる: A を描く → B = 1 - A → C に B を写す → 出力へ C を写す。A と C の寿命が重ならないので同じメモリを使う。最後の画像は FR-RG-01 と同じなので、FR-RG-01 で保存した候補をそのまま使う（テストシーンを増やさない） |

- ヒープと Placed Resource は、グラフの構成（リソースの大きさと寿命）が変わったときだけ作り直し、毎フレームは使い回す（D-ENG-37）。
- エイリアスを使わない形（リソースごとに別のメモリ）にも切り替えられるようにする（`RenderGraph::SetAliasingEnabled(bool)`）。エイリアスなしで描いた画像との比較に使う。

### 手順

1. `ComputeLifetimes` と `AssignTransientMemory` のテスト（下の 1〜3、GPU を使わない）を書き、スタブで失敗を確かめてから作る。
2. `MemoryAllocator` にヒープのメモリと Placed Resource の作成を足す。
3. `Compile()` と `Execute()` に、Placed Resource、エイリアスのバリア、最初の使用の前のクリアか `DiscardResource` を足す。
4. 寿命の重ならないリソースを含むグラフ（上の 4 パス。下の `AliasingGpuTests`）を、エイリアスあり・なしで描いて比べる。
5. `test_render_graph` を 4 パスに広げ、`RunTests.bat` の L2 で、FR-RG-01 で保存した候補と比べる（`--compare test_render_graph --gpu-validation --debug-layer`。FR-TST-01）。候補は書き換えない。
6. `RunTests.bat` を Debug と Release で実行する。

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
    // 上の 4 パス（A と C が同じメモリ）を、SetAliasingEnabled(true) と (false) で描いて読み戻す。
    // A と C のオフセットが同じであることを GetCompiledGraph() で確かめてから比べる。
    const auto result = SDEngine::CompareImages(with_aliasing, without_aliasing, WIDTH, HEIGHT);  // FR-TST-01
    MESSAGE("aliasing on/off max error: " << result.max_error);
    CHECK(result.mean_absolute_error <= tolerances.capture_pair.mean);  // 40_検証 の「2 枚のキャプチャ同士」の行（Tests/tolerances.json）
    CHECK(result.max_error <= tolerances.capture_pair.max);
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 割り当てが寿命と矛盾しない（CPU テスト） | `TransientAllocatorTests`（GPU を使わない） | doctest の結果（`Build/test-log.txt`） |
| 2. 画像テストが一致する | (a) エイリアスありの `test_render_graph` を `RunTests.bat` の L2 で、ヘッドレス実行と画像比較 CLI（FR-TST-01）で描き、候補と比べる（画像テストの行。GPU-Based Validation を有効にする）。(b) `AliasingGpuTests` で、エイリアスなしで描いた画像と比べる（2 枚のキャプチャ同士の行） | `Build/test-results.txt` の L2 の行、doctest の結果と「aliasing on/off max error」の行 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- `Tests/tolerances.json` に「2 枚のキャプチャ同士」の行がまだ無ければ、[40_検証](../../仕様書/品質/40_検証.md) §3.7 の値（≤ 1/255 / ≤ 8/255）を写して足す（FR-TST-01 が作ったファイルの形に合わせる）。

### 実装で確かめること

- 基準機（RTX Spark N1X）の Resource Heap Tier。Tier 2 なら、描画先とそれ以外のテクスチャを同じヒープに置ける。Tier 1 なら、ヒープを種類ごとに分ける。
- エイリアスで切り替わった直後のリソースを、クリアか `DiscardResource` なしで読むと、Debug Layer か GPU-Based Validation が警告するか（警告を消すために抑制しない。NFR-02）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 受け入れ条件 2 は、候補との比較（画像テストの行）に加えて、エイリアスなしで描いた画像との比較（2 枚のキャプチャ同士の行）も行う。
- 画像テストのシーンは、FR-RG-01 の `test_render_graph` を、寿命の重ならない中間テクスチャを持つ構成に広げて使う。最後の画像が変わらない広げ方（中間の写しを足す）にし、FR-RG-01 の候補をそのまま使う。

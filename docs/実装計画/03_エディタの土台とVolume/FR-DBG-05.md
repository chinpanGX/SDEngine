# FR-DBG-05 GPU メモリ表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§4 の「パネルと、先に要る機能」の Memory の行）、決定記録、規約から作った。D3D12MA によるメモリ確保（フレームリソースとメモリ確保 FR-RHI-03、02 で作る）と、トランジェントリソースのメモリ共有（FR-RG-04、02 で作る）の上に、Rendering Debugger の登録の仕組み（FR-DBG-01）で「Memory」パネルを足す。

### 受け入れ条件（仕様書のまま）

1. 値が D3D12MA の統計と一致する。

要件の本文: GPU メモリ: D3D12MA の使用量と予算、エイリアスで減った量。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/MemoryStats.h/.cpp` | `SDEngine::RenderHardwareInterface::GpuMemoryStats`（構造体）、`SDEngine::RenderHardwareInterface::GetGpuMemoryStats(Device&)` | D3D12MA の `Allocator::GetBudget` から、使用量（`UsageBytes`）と予算（`BudgetBytes`）を取る。バイト数は `uint64_t`（D-ENG-47）。D3D12MA のヘッダは RenderHardwareInterface の `.cpp` の中だけで読む（[cpp-runtime](../../rules/cpp-runtime.md)） |
| RenderGraph | `RenderGraph/TransientResourcePool.h`（02 の FR-RG-04 で作ったものを使う） | `TransientResourcePool::GetAliasingSavingsBytes()` | エイリアスで減った量 = トランジェントリソースの大きさの合計（エイリアスしなかったときの量） − エイリアスに使ったヒープの大きさの合計（D-DBG-06）。配置を作り直したときに 1 回計算して覚えておき、毎フレームは計算しない。02 で作ってあれば中身を確かめるだけ、無ければここで足す（リソースの大きさを知っているのはデバイスを持つプールなので、`RenderGraph` ではなくプールに置く） |
| RenderGraph | `RenderGraph/MemoryPanel.cpp`（値の元の RenderHardwareInterface と RenderGraph を両方参照できるため。FR-DBG-01 の決めたこと） | `MemoryPanel` | 「Memory」パネル。ローカル（VRAM）とローカルでない（システムメモリ）の 2 組の使用量と予算、エイリアスで減った量を `ReadOnlyValue` で出す。値を書くときに `GetGpuMemoryStats` と、フレームを持つ側（Runtime.exe の組み立て）が登録したプールの `GetAliasingSavingsBytes` を呼ぶ（送る間隔のときだけ。毎フレームは呼ばない） |
| Editor | FR-DBG-01 の組み立てで出る | — | 新しい C# のクラスは作らない（`ReadOnlyValue` の部品で足りる）。表示は MiB で小数 1 桁（パネルが文字にして送る。テストではバイトで比べる） |

- D3D12MA の `.cpp` のビルドは FR-RHI-03 で足す（[libraries](../../rules/libraries.md) の「`.cpp` のビルドは未設定」）。この要件では足さない。
- 値の取り方は、パネルが書く値と、テストが D3D12MA から直接取る値が、同じ関数（`GetGpuMemoryStats`）を通らないようにする。テストは D3D12MA の API を直接呼んで比べる。

### 手順

1. `GetGpuMemoryStats` のテストを先に書く（下の 1）。テストは D3D12MA の `GetBudget` を直接呼んだ値と比べる。
2. `GetAliasingSavingsBytes` のテストを、答えの分かっている小さなグラフで書く（下の 2）。
3. `MemoryPanel` を作り、パネルが書く値が、同じ時点の D3D12MA の統計と一致することを確かめる（下の 3）。
4. `Tests\RunTests.bat` を回す。

### テストコード（`Tests/Runtime.Tests/RenderHardwareInterface/`、`Tests/Runtime.Tests/RenderGraph/`）

```cpp
// RenderHardwareInterface/GpuMemoryStatsTests.cpp
TEST_CASE("GetGpuMemoryStats returns the same usage and budget as D3D12MA")                  // 1
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    auto buffer = SDEngine::RenderHardwareInterface::Buffer::Create(**device, {.size_bytes = 4 * 1024 * 1024});   // 使用量を 0 でなくする
    REQUIRE(buffer.has_value());

    D3D12MA::Budget local = {};
    D3D12MA::Budget non_local = {};
    (*device)->GetMemoryAllocator().GetNativeAllocator().GetBudget(&local, &non_local);   // テストだけが D3D12MA を直接見る（FR-RHI-03）
    const SDEngine::RenderHardwareInterface::GpuMemoryStats stats = SDEngine::RenderHardwareInterface::GetGpuMemoryStats(**device);

    CHECK(stats.local.usage_bytes == local.UsageBytes);
    CHECK(stats.local.budget_bytes == local.BudgetBytes);
    CHECK(stats.non_local.usage_bytes == non_local.UsageBytes);
    CHECK(stats.non_local.budget_bytes == non_local.BudgetBytes);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// RenderGraph/AliasingSavingsTests.cpp（2）
TEST_CASE("aliasing savings are the transient total minus the aliasing heap total")
{
    // 寿命が重ならない同じ大きさ（4 MiB）のトランジェント 2 つを、エイリアスで 1 つのヒープに置くグラフ
    // → トランジェントの合計 8 MiB − ヒープの合計 4 MiB = 4 MiB（1 つ分）
    // 寿命が重なる 2 つ → 減った量は 0
}

// RenderGraph/MemoryPanelTests.cpp（3）
TEST_CASE("the Memory panel writes the D3D12MA statistics of the same moment")
{
    // パネルの WriteValues の結果（使用量、予算）と、直後に D3D12MA から直接取った値が一致する。
    // 間で確保が起きないように、テストの中で確保を止めて比べる
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- `Buffer::Create(Device&, const BufferDesc&)`（`size_bytes`）は 02 の FR-RHI-04、`MemoryAllocator::GetNativeAllocator()`（`D3D12MA::Allocator&`）は 02 の FR-RHI-03 で作るもの。テストの `.cpp` は `D3D12MemAlloc.h` を直接読む（テストの exe だけ。公開ヘッダには出さない）。
- 2 のテストは、02 の FR-RG-04 の `AliasingGpuTests` と同じ組み方（デバイスを持たない `RenderGraph` と、`TransientResourcePool`）で組み、プールの `GetAliasingSavingsBytes()` を見る。リソースの大きさは `GetResourceAllocationInfo` で決まるので、期待値はテストの中で同じ関数で求めた大きさから作る。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 値が D3D12MA の統計と一致 | 上の 1 と 3（doctest。GPU を使う） | `Build/test-log.txt` の doctest の結果 |
| エイリアスで減った量（D-DBG-06 の定義） | 上の 2 | 同上 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | 同上 |

- パネルの画面は、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 先に要るもの

- 「フレームリソースとメモリ確保」（FR-RHI-03。02）: `MemoryAllocator`（D3D12MA）と `GetNativeAllocator()`。
- 「bindless とテクスチャ読み込み」（FR-RHI-04。02）: `Buffer::Create`。
- 「トランジェントリソースのメモリ共有」（FR-RG-04。02）: `TransientResourcePool` と `GetAliasingSavingsBytes()`。
- 「Rendering Debugger の登録の仕組み」（FR-DBG-01。03）: `SDENGINE_DEBUG_PANEL`、`ReadOnlyValue`。

### 実装で確かめること

- `GetBudget` の値は、OS の予算の更新の間隔で変わる。パネルの値と直接取った値を、同じ時点で取れば一致するか（間に別のスレッドの確保が入らないか）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 「エイリアスで減った量」は、Render Graph のトランジェントリソースの大きさの合計（エイリアスしなかったときの量）から、エイリアスに使ったヒープの大きさの合計を引いた値（D-DBG-06 と同じ）。受け入れ条件の「D3D12MA の統計と一致」は、使用量と予算に当てる。
2. 使用量と予算は、`GetBudget` が返すローカル（VRAM）とローカルでない（システムメモリ）の 2 組とも出す。
3. 表示の単位は MiB で小数 1 桁（値そのものは、テストではバイトで比べる）。
4. （2026-11-23）テストが D3D12MA を直接見る口は、02 の FR-RHI-03 の `MemoryAllocator::GetNativeAllocator()`（前に書いた `GetAllocatorForTest()` は無いので取りやめた）。エイリアスで減った量は、02 の FR-RG-04 の `TransientResourcePool::GetAliasingSavingsBytes()` に置く（`RenderGraph` はデバイスを持たず、リソースの大きさを知らないため）。

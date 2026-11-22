# FR-RHI-03 フレームリソースとメモリ確保

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2、§3.1）、[40_検証](../../仕様書/品質/40_検証.md) §3.7 の暫定値の表、決定記録（D-ENG-09、D-ENG-37、D-TST-11）、規約から作った。「画面クリアと三角形」の FR-RHI-01 の `Device`、`CommandList`、`Texture`、`ReadbackBuffer` を、フレーム・イン・フライトの形に広げる。

### 受け入れ条件（仕様書のまま）

1. Debug Layer のエラーが 0。
2. 1000 フレーム連続で動かし、フレーム 100 とフレーム 1000 で、D3D12MA の確保バイト数と確保数が完全一致する（L2。決定的な値）。
3. プロセスのプライベートバイト数の増加（フレーム 100 → 1000）は、暫定値（案）1 MB 以下で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/MemoryAllocator.h/.cpp` | `SDEngine::RenderHardwareInterface::MemoryAllocator` | `D3D12MA::Allocator` のラッパ。`CreateResource()`、`GetStatistics()`（確保バイト数と確保数。`MemoryStatistics` 構造体、`uint64_t` と `uint32_t`）。`GetNativeAllocator()`（`D3D12MA::Allocator&`。公開ヘッダでは `namespace D3D12MA { class Allocator; }` の前方宣言だけにする。テストが D3D12MA の値を直接取って比べるため。GPU メモリ表示 FR-DBG-05 のテストが使う）。`Device` が 1 つ持ち、`Device::GetMemoryAllocator()` で返す |
| RenderHardwareInterface | `RenderHardwareInterface/Fence.h/.cpp` | `SDEngine::RenderHardwareInterface::Fence` | `ID3D12Fence` と待つためのイベント（Win32。D-ENG-27）。`Signal(queue)` は信号の値を返す。`Wait(value)`、`GetCompletedValue()`。FR-RHI-01 の `Device` が持つフェンスを、これに置き換える |
| RenderHardwareInterface | `RenderHardwareInterface/CommandAllocatorPool.h/.cpp` | `SDEngine::RenderHardwareInterface::CommandAllocatorPool` | 使い終わったコマンドアロケータを、フェンスの値と一緒に返してもらい、その値を GPU が過ぎたら `Reset()` して使い回す |
| RenderHardwareInterface | `RenderHardwareInterface/RingAllocator.h` | `SDEngine::RenderHardwareInterface::RingAllocator` | リングのオフセットの計算だけ（GPU を使わない）。`Allocate(size, alignment)` は `std::optional<uint64_t>`（空きが足りなければ空）。`Retire(frame_fence_value)`、`Reclaim(completed_fence_value)` |
| RenderHardwareInterface | `RenderHardwareInterface/UploadRingBuffer.h/.cpp` | `SDEngine::RenderHardwareInterface::UploadRingBuffer` | 起動時に 1 回作り、ずっと Map したままのアップロード用バッファ。`RingAllocator` で場所を決め、`UploadAllocation`（書き込み先の `std::span<std::byte>`、GPU の仮想アドレス、オフセット）を返す。大きさは 32 MiB を 1 つ（起動時に作る）。1 フレームで足りなければプログラムのバグとして `SDEngine::Check` で止める。テクスチャの読み込みのような大きな転送はリングを使わず、その場で作る一時的なアップロードバッファで送る（FR-RHI-04） |
| RenderHardwareInterface | `RenderHardwareInterface/FrameResources.h/.cpp` | `SDEngine::RenderHardwareInterface::FrameResources` | `Create(Device&, uint32_t frame_count = 2)`。フレーム・イン・フライトの数は 2 か 3 で、範囲の外は `SDEngine::Check` で止める（D-ENG-09 の「2〜3」。既定は遅延の小さい 2）。その数だけ、フレームごとのフェンスの値を持つ。`BeginFrame()` は、使い回すフレームの GPU の完了を待ち、そのフレームのアロケータとリングの場所を返してもらう。`EndFrame()` はキューに信号を出す。`GetCommandList()`、`GetUploadRing()`（1 本を共有する `UploadRingBuffer`。D-ENG-68）、`GetFrameFenceValue()`（今のフレームの `EndFrame()` が出す信号の値）、`GetCompletedFenceValue()`（GPU が過ぎた値）。後の 2 つは、GPU の完了のあとに解放するもの（ディスクリプタの番号、一時的なアップロードバッファ、テクスチャ。FR-RHI-04）の待ち合わせに使う |
| RenderHardwareInterface | `RenderHardwareInterface/Texture.h/.cpp`（変える） | — | 確保を `MemoryAllocator` に替える（FR-RHI-01 の `CreateCommittedResource` から） |
| Core | `Core/ProcessMemory.h/.cpp` | `SDEngine::GetPrivateBytes()` | `GetProcessMemoryInfo` の `PrivateUsage` を `uint64_t` で返す。受け入れ条件 3 の計測と、Runtime.exe のログに使う |
| Runtime.exe | `main.cpp`（変える） | — | 毎フレームのクリアと三角形を `FrameResources` で回す。終わるときに D3D12MA の統計とプライベートバイト数をログに書く |

- D3D12 Memory Allocator の `.cpp` は「ビルドは未設定」（[libraries](../../rules/libraries.md)）。RenderHardwareInterface.vcxproj に `D3D12MemAlloc.cpp` を足し、`libraries.md` の表の「ビルド」の欄を直す（足し方は `libraries.md` に従う）。
- 毎フレーム通る処理なので、定常状態でヒープを確保しない（D-ENG-37）。プールとリングのコンテナは、起動時に `reserve()` し、`clear()` で使い回す。
- コマンドの記録はシングルスレッド（D-ENG-09）。

### 手順

1. RenderHardwareInterface.vcxproj に D3D12MA の `.cpp` を足し、`MemoryAllocator` を作る。`Texture` の確保をこれに替え、FR-RHI-01 と FR-RHI-02 のテストが通ることを確かめる。
2. `RingAllocator` を作る。GPU を使わないテストを先に書く（下の 1）。
3. `Fence`、`CommandAllocatorPool`、`UploadRingBuffer`、`FrameResources` を作る。
4. 1000 フレームのテスト（下の 2）を通す。
5. Runtime.exe を `FrameResources` で回し、`RunTests.bat` の Runtime.exe の起動（`--frames 3 --debug-layer`）と、L2 の `test_triangle` の画像テスト（FR-TST-01）が通ったままであることを確かめる。
6. 測ったプライベートバイト数の増加を、値と日付、基準機（RTX Spark N1X）かどうかと一緒に、[実装で確定すること](../../仕様書/実装で確定すること.md) の「メモリの増加（1000 フレーム）」の行に書き足す。

### テストコード（`Tests/Runtime.Tests/RenderHardwareInterface/`）

```cpp
// RenderHardwareInterface/RingAllocatorTests.cpp（GPU を使わない）
TEST_CASE("RingAllocator aligns, wraps and reclaims by fence value")
{
    SDEngine::RenderHardwareInterface::RingAllocator ring(1024);
    CHECK(ring.Allocate(100, 256) == 0);
    CHECK(ring.Allocate(100, 256) == 256);  // 揃えの分だけ進む
    ring.Retire(1);                          // フレーム 1 の分を締める
    CHECK(ring.Allocate(600, 256) == std::nullopt);  // フレーム 1 が終わるまでは空きが足りない
    ring.Reclaim(1);
    CHECK(ring.Allocate(600, 256).has_value());  // 先頭に戻って取れる
}

// RenderHardwareInterface/FrameResourcesTests.cpp（受け入れ条件 1〜3。L2 の決定的な値は doctest の GPU のテストで判定する。D-TST-11）
TEST_CASE("1000 frames keep D3D12MA statistics identical between frame 100 and frame 1000")
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    auto frames = SDEngine::RenderHardwareInterface::FrameResources::Create(**device);  // 既定の 2 フレーム
    REQUIRE(frames.has_value());
    // 描画先、読み戻し先を作る ...

    SDEngine::RenderHardwareInterface::MemoryStatistics at_frame_100 = {};
    uint64_t private_bytes_at_100 = 0;
    for (uint32_t frame = 1; frame <= 1000; ++frame)
    {
        (*frames)->BeginFrame();
        // リングに定数を書き、クリアと三角形を記録して実行する
        (*frames)->EndFrame();
        if (frame == 100)
        {
            at_frame_100 = (*device)->GetMemoryAllocator().GetStatistics();
            private_bytes_at_100 = SDEngine::GetPrivateBytes();
        }
    }
    (*frames)->WaitIdle();
    const auto at_frame_1000 = (*device)->GetMemoryAllocator().GetStatistics();
    CHECK(at_frame_1000.allocation_bytes == at_frame_100.allocation_bytes);
    CHECK(at_frame_1000.allocation_count == at_frame_100.allocation_count);

    const uint64_t growth = SDEngine::GetPrivateBytes() - private_bytes_at_100;  // 減ったときの扱いは実装で確かめる
    MESSAGE("private bytes growth (frame 100 -> 1000): " << growth);  // 測った値を記録する
    CHECK(growth <= 1024 * 1024);  // 暫定値（案）1 MB
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("FrameResources runs 1000 frames with 3 frames in flight as well")
{
    // FrameResources::Create(**device, 3) で同じ 1000 フレームを回し、D3D12MA の統計が一致し、Debug Layer のメッセージが 0
}
```

- フレーム・イン・フライトの数が 2、3 の外（1 や 4）なら `SDEngine::Check` で止まることは、子プロセスのテスト（`ChildProcess.h`）で確かめる。リングが 1 フレームで足りないときも同じ。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Debug Layer のエラー 0 | テストの `GetDebugMessageCount() == 0`。`RunTests.bat` の Runtime.exe の起動 | `Build/test-results.txt`、`Build/test-log.txt` |
| 2. D3D12MA の統計の完全一致 | `FrameResourcesTests`（GPU で 1000 フレーム回す。ウィンドウを使わない。L2 の決定的な値なので doctest の GPU のテストで判定する。D-TST-11） | doctest の結果（`Build/test-log.txt`） |
| 3. プライベートバイト数の増加 | 同じテストの `MESSAGE` の行と、1 MB 以下の判定 | `Build/test-log.txt` の「private bytes growth」の行と、[実装で確定すること](../../仕様書/実装で確定すること.md) の「メモリの増加（1000 フレーム）」の行に書き足した値（手順 6） |
| フレーム数 2 と 3、範囲の外 | `FrameResourcesTests` の「3 frames in flight」と子プロセスのテスト | doctest の結果 |
| リングの計算 | `RingAllocatorTests` | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 受け入れ条件 1 は「エラー 0」だが、L0 は「エラーと警告が 0」（NFR-02、[40_検証](../../仕様書/品質/40_検証.md) §3.1）なので、警告も 0 で判定する。

### 実装で確かめること

- D3D12MA の「確保バイト数と確保数」に、`D3D12MA::TotalStatistics` のどの値を使うか（`Total.Stats` の `AllocationBytes` と `AllocationCount` の案で進める）。
- プライベートバイト数が、Debug Layer やドライバの事情で、フレーム 100 → 1000 のあいだに揺れるか。揺れが 1 MB を超えたら、暫定値を変えずに記録して報告する（[development-rules](../../development-rules.md) §2.2）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- フレーム・イン・フライトの数は `FrameResources::Create` の引数で 2 か 3 を選び、範囲の外は `SDEngine::Check` で止める。既定は 2。
- アップロードのリングバッファは起動時に 32 MiB を 1 つ作り、1 フレームで足りなければ `SDEngine::Check` で止める。大きな転送は一時的なアップロードバッファで送る（FR-RHI-04）。D-ENG-09 の「フレームごとのリングバッファ」は、この 1 本を共有し、フレームごとの範囲をフェンスで返す形と読む（D-ENG-68）。後でページの置き場に替えても、`UploadRingBuffer` の外から使う形は変えない。
- 受け入れ条件 2 の L2 は、doctest の GPU のテストで判定する（D-TST-11）。
- （2026-11-23）`MemoryAllocator::GetNativeAllocator()` と、`FrameResources` の `GetUploadRing()`、`GetFrameFenceValue()`、`GetCompletedFenceValue()` を持たせる。GPU メモリ表示（FR-DBG-05）のテストが D3D12MA を直接見るためと、テクスチャの転送と解放を RenderPipeline が行う（D-ENG-53。FR-RHI-04）ため。この要件をこれより前に作り終えていたら、FR-RHI-04 の初めに足す。
- プライベートバイト数の測った値は `Build/test-log.txt` に出し、値と日付、基準機かどうかを [実装で確定すること](../../仕様書/実装で確定すること.md) の「メモリの増加（1000 フレーム）」の行に書き足す。

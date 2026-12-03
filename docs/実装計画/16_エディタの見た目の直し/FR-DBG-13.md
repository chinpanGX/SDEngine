# FR-DBG-13 PIX の HUD を出さない

| 項目 | 内容 |
|---|---|
| まとまり | [16 エディタの見た目の直し](../16_エディタの見た目の直し.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md)）、D-DBG-08、PIX のキャプチャ（FR-DBG-08）から作った。

### 受け入れ条件（仕様書のまま）

PIX がある環境で、DLL を読み込んだあとの `PIXSetHUDOptions` の呼び出しが成功を返し、そのあとも FR-DBG-08 のキャプチャのテストが通る。PIX が無い環境ではスキップ（FR-DBG-08 と同じ）。HUD の見た目は自動では見ない。

### 今の形（2026-12-03 に調べた）

- ビューの左上の「GPU Captures taken 0, Frame Time 16 ms」は、`WinPixGpuCapturer.dll` が出す HUD で、リポジトリのコードではない。
- DLL は `Runtime/RenderHardwareInterface/PixCapture.cpp` の `PixCapture::LoadCapturer` が読む（`LoadLibraryExW` のあと、118 行目でログを出し、119 行目で `available = true`）。
- `PIXSetHUDOptions` と `PIX_HUD_SHOW_ON_NO_WINDOWS` は、WinPixEventRuntime 1.0.240308001 の `pix3.h` にある。`pix3.h` は RenderHardwareInterface の `pch.h` で読んでいる。
- PIX の DLL が要るテストは、doctest のスイート `RequiresPix`（`Tests/Runtime.Tests/RenderHardwareInterface/PixCaptureTests.cpp:98`）に入れ、PIX が無い環境では `RunTests.bat` がスイートごと外す。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `PixCapture.cpp`（変える） | `PixCapture::LoadCapturer` | DLL を読めたあと（118 行目のログの前後）で `PIXSetHUDOptions(PIX_HUD_SHOW_ON_NO_WINDOWS)` を呼ぶ。成功は `LogInfo`（例: `PIX の HUD を隠した`）、失敗の HRESULT は `LogWarning`（値を 16 進で出す）だけで、`available` は true のまま続ける |
| Runtime.Tests | `Tests/Runtime.Tests/RenderHardwareInterface/PixCaptureTests.cpp`（足す） | — | `RequiresPix` のスイートに 1 つ足す。既存のキャプチャのテストと同じく Runtime.exe を子のプロセスで動かし、ログの行を見る |

### 手順

1. テストを先に書き、失敗を確かめる（PIX がある環境）。
2. `LoadCapturer` に呼び出しを足す。
3. `RequiresPix` のスイートを回す（FR-DBG-08 のキャプチャのテストも含む）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderHardwareInterface/PixCaptureTests.cpp の TEST_SUITE("RequiresPix") の中
TEST_CASE("PIX HUD is hidden after the capturer is loaded")
{
    if (!RenderHardwareInterface::PixCapture::FindCapturerPath())
    {
        std::fputs("PIX-SKIP: WinPixGpuCapturer.dll が見つからない\n", stdout);
        return;
    }
    // DLL はデバイスより先に読む必要があるので、テストのプロセスの中では読まない。既存のキャプチャのテストと同じく子のプロセスで動かす
    const auto result = SDEngine::Tests::RunChildProcess(RuntimeExePath(), L"--pix --scene test_triangle --frames 2");
    REQUIRE(result.exit_code == 0);
    CHECK(result.output.find("PIX の HUD を隠した") != std::string::npos);   // ログの行と出力の取り方は実装に合わせる
}
```

- 既存のテストの `PIX-SKIP` の出し方、`RuntimeExePath()`、`RunChildProcess` の引数と戻り値に合わせる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| HUD を隠す呼び出しが成功し、キャプチャのテストが通る | `sd.ps1 build -Project Runtime.Tests` のあと `Build\tests\Debug\Runtime.Tests.exe -ts="RequiresPix"` | doctest の結果の行 |
| PIX が無い環境ではスキップ | `SDENGINE_PIX_ROOT` を空のフォルダにして同じコマンド（`RunTests.bat` の外し方に合わせる） | 結果の行 |
| （規約）警告 0 | `sd.ps1 build -Project RenderHardwareInterface` | 結果の 1 行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- HUD が消えたことは、エディタを PIX ありで起動したスクリーンショットを証拠に残す（自動の合否には使わない）。

### 実装で確かめること

- `PIXSetHUDOptions` が、`LoadLibraryExW` の直後に呼んで効くか（DLL がまだウィンドウを見ていない時点でよいか）。効かなければ、最初のフレームの前に呼ぶ所を探し、報告する。
- ARM64 の WinPixEventRuntime のライブラリに、この関数の実体があるか（リンクのエラーが出たら、実装せずに報告する）。

### 確認したいこと

- 無い（D-DBG-08 で決めた範囲で作る）。

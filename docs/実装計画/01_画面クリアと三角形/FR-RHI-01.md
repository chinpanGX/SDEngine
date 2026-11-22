# FR-RHI-01 ウィンドウ・D3D12 初期化と画面クリア

| 項目 | 内容 |
|---|---|
| まとまり | [01 画面クリアと三角形](../01_画面クリアと三角形.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形の試し。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2）、決定記録（D-TST-08、D-ENG-51、D-TST-11、D-PH-14）、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。

### 受け入れ条件（仕様書のまま）

1. Debug Layer のエラーと警告が 0（NFR-02。抑制しない。[40_検証](../../仕様書/品質/40_検証.md) §3.1）。
2. 起動ログに SDK バージョン 620 が出る（D-ENG-02）。
3. ヘッドレスで 1 フレーム描き、読み戻した全画素が、指定したクリア色と各チャンネル ±1/255 以内（L2。[40_検証](../../仕様書/品質/40_検証.md) の許容値の表）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Log.h/.cpp` | `SDEngine::LogInfo` / `LogWarning` / `LogError` | 起動ログを出す最小のログ。標準出力（警告とエラーは標準エラー）とデバッガの出力に書く。Console に送る仕組み（FR-EDT-12）は、そのときに広げる |
| Core | `Core/Window.h/.cpp` | `SDEngine::Window` | Win32 のウィンドウ。W 版の API で作る（D-ENG-43）。`Create(title, width, height)` は `Result<std::unique_ptr<Window>>` を返す。`PumpMessages()` は閉じられたら `false`。`GetHandle()`、`GetWidth()`、`GetHeight()` |
| RenderHardwareInterface | `RenderHardwareInterface/Device.h/.cpp` | `SDEngine::RenderHardwareInterface::Device` | DXGI のファクトリ、アダプタ（高性能のもの）、`ID3D12Device`、直接コマンドキュー、フェンス。`DeviceDesc::enable_debug_layer` で Debug Layer を有効にし、`ID3D12InfoQueue1::RegisterMessageCallback` でエラーと警告を数えてログに書く（抑制しない）。`GetDebugErrorCount()`、`GetDebugWarningCount()`、`GetDebugMessageCount()`、`ExecuteAndWait(CommandList&)`、`WaitForIdle()`。Debug Layer のメッセージを数えられない（`ID3D12InfoQueue1` が無い）ときは作らずに失敗を返す |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp` | `SDEngine::RenderHardwareInterface::CommandList` | コマンドアロケータとグラフィックスのコマンドリストを 1 組持つ薄いラッパ。`Create(Device&)` は `Result<std::unique_ptr<CommandList>>`。`Begin()` と `End()` は `Result<void>`。`Transition()`、`ClearRenderTarget()`、`CopyTextureToReadback()`。クリアとコピーは、テクスチャを要る状態へ自動で遷移させる（状態は `Texture` が持つ）。フレーム・イン・フライトとアロケータのプールは FR-RHI-03 で作る |
| RenderHardwareInterface | `RenderHardwareInterface/Texture.h/.cpp` | `SDEngine::RenderHardwareInterface::Texture` | 描画先にできる 2D テクスチャ（ヘッドレスの描画先）と、その RTV と今の状態。`CreateRenderTarget(Device&, width, height, format)`、外で作ったリソース（バックバッファ）を包む `WrapRenderTarget()`。最適なクリア値を作るときに渡し、同じ色でクリアする（渡さないと警告 ID 820、違う色でクリアしても警告が出るため） |
| RenderHardwareInterface | `RenderHardwareInterface/Readback.h/.cpp` | `SDEngine::RenderHardwareInterface::ReadbackBuffer` | テクスチャを CPU に読み戻すバッファ。`Read()` は行の詰め物を除いた `Result<std::vector<uint8_t>>` を返す（`Map` が失敗しうるため）。FR-TST-01 の画像の書き出しでも使う |
| RenderHardwareInterface | `RenderHardwareInterface/SwapChain.h/.cpp` | `SDEngine::RenderHardwareInterface::SwapChain` | `Window` の HWND に作るスワップチェーン（フリップ、2 枚、`R8G8B8A8_UNORM`）と RTV。`GetCurrentBackBuffer()`、`Present()` |
| RenderHardwareInterface | `RenderHardwareInterface/Format.h/.cpp`、`Internal.h` | `SDEngine::RenderHardwareInterface::Format` | 公開ヘッダに DXGI の型を出さないための形式の型と、`DXGI_FORMAT` への変換（`Internal.h` は RenderHardwareInterface の `.cpp` だけが読む） |
| RenderHardwareInterface | `RenderHardwareInterface/AgilitySdk.h/.cpp` | `SDEngine::RenderHardwareInterface::GetLoadedAgilitySdkVersion()` | 読み込まれた `D3D12Core.dll` の場所とファイルの版を返す。`.\D3D12\` から読まれ、版が 1.620.x であることを確かめるため |
| Runtime.exe | `Runtime/Runtime/AgilitySdkExports.cpp` | `D3D12SDKVersion`、`D3D12SDKPath` | `extern "C" __declspec(dllexport)` で 620 と `".\\D3D12\\"` を書き出す（D-ENG-02）。exe の中に置く決まりなので、RenderHardwareInterface ではなくここ |
| Runtime.exe | `Runtime/Runtime/main.cpp` | `main` | ウィンドウ、デバイス、スワップチェーンを作り、毎フレームにクリアして Present する。`--frames N` で N フレーム描いて終える（`RunTests.bat` が使う）。`--debug-layer` で Release でも Debug Layer を有効にする。終わるときに Debug Layer のエラーと警告の数をログに書き、1 つでもあれば終了コード 1。知らない引数は終了コード 2（D-ENG-57） |

- `d3d12.h` と `dxgi` のヘッダは RenderHardwareInterface の `.cpp` と RenderHardwareInterface の `pch.h` だけが読む（[cpp-runtime](../../rules/cpp-runtime.md)）。RenderHardwareInterface の公開ヘッダは前方宣言を使い、COM のポインタは `Microsoft::WRL::ComPtr` で持つ。
- 失敗は `Result`（`HRESULT`）で返し、呼び出し側が確かめる。バグ（`nullptr` の受け取りなど）は `SDEngine::Check` で止める。
- ライブラリの依存は今のまま（RenderHardwareInterface → Core）。Runtime.exe は RenderHardwareInterface と Core を参照に足す。

### 手順

0. テストのフォルダ分け（`Tests/Runtime.Tests/Core/` と `Common/`）が、前の要件「C++ の単体テスト」（FR-TST-02）の手順 1 で済んでいることを確かめる（決めたことの 4）。新しいテストは `Tests/Runtime.Tests/RenderHardwareInterface/` に置き、Runtime.Tests.vcxproj に RenderHardwareInterface の参照を足す。
1. RenderHardwareInterface の `pch.h` に `d3d12.h`、`dxgi1_6.h`、`wrl/client.h` を足す（D-ENG-35。外部のヘッダは使うライブラリの PCH に入れる）。`d3d12.lib`、`dxgi.lib`、`version.lib` は、使う `.cpp` に `#pragma comment(lib, ...)` で書く（RenderHardwareInterface.vcxproj の `Lib` の `AdditionalDependencies` で静的ライブラリにまとめると、LNK4006 の警告が出るため。2026-11-22 に確かめた）。
2. `Core/Log` を作る（テストは標準出力の中身を見る）。
3. `RenderHardwareInterface::Device` を作る。テストを先に書く（下の 1、2）。
4. `RenderHardwareInterface::Texture`、`CommandList`、`ReadbackBuffer` を作り、ヘッドレスのクリアのテストを通す（下の 3）。
5. `RenderHardwareInterface::GetLoadedAgilitySdkVersion` と、Runtime.exe の `AgilitySdkExports.cpp` を作る（下の 4）。テストの exe にも同じ書き出しを置く（`Tests/Runtime.Tests/AgilitySdkExports.cpp`。テストの exe は `d3d12.h` を読めるので、`D3D12_SDK_VERSION` と `static_assert` で 620 を確かめる）。
6. `Core/Window` と `RenderHardwareInterface::SwapChain` を作り、Runtime.exe の `main` で毎フレームのクリアと Present を行う。
7. `RunTests.bat` の「L1 Runtime.exe starts and exits with code 0」を `Runtime.exe --frames 3 --debug-layer` に変え（行の名前は「L1 Runtime.exe draws 3 frames with no Debug Layer errors or warnings」）、ログに SDK の版と Debug Layer の数が出ることを確かめる。

### テストコード（`Tests/Runtime.Tests/RenderHardwareInterface/`）

```cpp
// RenderHardwareInterface/DeviceTests.cpp
TEST_CASE("Device is created with the debug layer and reports no debug messages")
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// RenderHardwareInterface/HeadlessClearTests.cpp（受け入れ条件 3。ウィンドウもスワップチェーンも使わない）
TEST_CASE("clearing an offscreen render target reads back the clear color within 1/255")
{
    constexpr uint32_t WIDTH = 64;
    constexpr uint32_t HEIGHT = 64;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    constexpr std::array<uint8_t, 4> EXPECTED = {64, 128, 191, 255};  // round(c × 255)

    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    auto target = SDEngine::RenderHardwareInterface::Texture::CreateRenderTarget(**device, WIDTH, HEIGHT, Format::Rgba8Unorm);
    auto readback = SDEngine::RenderHardwareInterface::ReadbackBuffer::Create(**device, *target);
    REQUIRE(target.has_value());
    REQUIRE(readback.has_value());

    SDEngine::RenderHardwareInterface::CommandList commands = ...;  // Device から作る
    commands.Begin();
    commands.ClearRenderTarget(**target, CLEAR_COLOR);
    commands.CopyTextureToReadback(**target, **readback);
    commands.End();
    (*device)->ExecuteAndWait(commands);

    const std::vector<uint8_t> pixels = (*readback)->Read();
    REQUIRE(pixels.size() == WIDTH * HEIGHT * 4);
    uint32_t mismatches = 0;
    for (const auto& [index, value] : std::views::enumerate(pixels))
    {
        const int32_t expected = EXPECTED[static_cast<uint32_t>(index) % 4];
        if (std::abs(static_cast<int32_t>(value) - expected) > 1)
        {
            ++mismatches;
        }
    }
    CHECK(mismatches == 0);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// RenderHardwareInterface/AgilitySdkTests.cpp（受け入れ条件 2）
TEST_CASE("the Agility SDK 1.620 is loaded from the D3D12 folder next to the exe")
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = false});
    REQUIRE(device.has_value());
    const auto sdk = SDEngine::RenderHardwareInterface::GetLoadedAgilitySdkVersion();
    REQUIRE(sdk.has_value());
    CHECK(sdk->minor == 620);
    CHECK(sdk->path.find("\\D3D12\\D3D12Core.dll") != std::string::npos);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- `Core/Log` のテストは、子プロセスのテスト（`ChildProcess.h`）で標準出力の中身を確かめる。
- 許容値の ±1/255 は、今はテストに直書きする。このまとまりの最後の「ヘッドレス実行と画像比較 CLI」（FR-TST-01）で `Tests/tolerances.json` に移す（決めたことの 5）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Debug Layer のエラーと警告が 0 | 上のテストの `GetDebugMessageCount() == 0`。`RunTests.bat` が `Runtime.exe --frames 3 --debug-layer` を Debug と Release で実行し、終了コード 0 | `Build/test-results.txt` の 2 行と、`Build/test-log.txt` の「Debug Layer: エラー 0、警告 0」の行 |
| 2. 起動ログに SDK バージョン 620 | `AgilitySdkTests`。Runtime.exe が起動時に版と `D3D12Core.dll` の場所をログに書く | `Build/test-log.txt` の Runtime.exe の起動ログの行 |
| 3. ヘッドレスで 1 フレーム描いて ±1/255 | `HeadlessClearTests`（GPU で描いて読み戻す。ウィンドウを使わない。D-TST-08） | doctest の結果（`Build/test-log.txt`） |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 窓が実際に開き、クリア色で塗られることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- 読み込まれた Agility SDK の版の取り方。`D3D12Core.dll` のファイルの版を読む案で進め、もっと直接に取れる API があれば、そちらに替える。
- Debug Layer のメッセージのうち、Windows の版やドライバで出る消せない警告が出たら、抑制せずに、この要件を保留にして理由を書く（NFR-02）。
- 2026-11-22: 開発機（Arm64 の Windows 11、ビルド 28000）では Debug Layer を有効にできなかった（`D3D12GetDebugInterface` が `0x887A002D`。Agility SDK の `D3D12SDKLayers.dll` が読まれない）。経緯は [開発環境の導入記録](../../notes/開発環境の導入記録.md) §1.3 の 3。直るまで、受け入れ条件 1 と Debug Layer を使うテストは確かめられない。同じ日に解決した（Graphics Tools が再起動待ちのままだった。高速スタートアップのため「再起動」を選ぶ）。
- 2026-11-22: Debug Layer が、最適なクリア値を渡さずに作った描画先のクリアに警告を出した（ID 820。「クリア値を渡していないので遅くなりうる」）。上の表の「最適なクリア値は渡さない」は誤りで、作るときにクリア値を渡し、同じ色でクリアする形に直す。

### 決めたこと（2026-11-22。作業の計画の「確認したいこと」への回答）

1. 受け入れ条件 3 は、doctest の GPU のテスト（上の `HeadlessClearTests`）で確かめる（D-TST-08。値を測る L2 の条件を doctest の GPU のテストで判定してよいことは D-TST-11 で広げられた）。ヘッドレス実行の CLI（FR-TST-01）は、このまとまりの最後（FR-RHI-02 のあと）に作るので、この要件の時点ではまだ無い（D-PH-14、D-TST-11）。
2. ウィンドウはメインスレッドで作る。エディタに埋め込むときのウィンドウスレッドは、埋め込みを作るときに分ける（D-ENG-51）。
3. Debug Layer は、Debug の構成では既定で有効、Release は `--debug-layer` を付けたときだけ有効。`RunTests.bat` は両方の構成で付ける（D-ENG-51）。
4. テストはライブラリごとのフォルダに置く（[project-structure](../../project-structure.md)）。今の Core のテストを `Tests/Runtime.Tests/Core/` に移し、新しいテストは `Tests/Runtime.Tests/RenderHardwareInterface/` に置く。D-PH-14 で「C++ の単体テスト」（FR-TST-02）がこの要件より前になったので、移すのは FR-TST-02 の手順 1 で行い、この要件の手順 0 では済んでいることを確かめる。
5. テストに直書きした許容値（±1/255）は、「ヘッドレス実行と画像比較 CLI」（FR-TST-01）で `Tests/tolerances.json` に移す（FR-TST-05 の決めたことの 1）。
6. `LogTests` の 3 件（行末が `\r\n` で失敗）は、ログの出力先の標準出力と標準エラーをバイナリのモードにして、改行を LF にそろえて直す。テストの期待は変えない（D-ENG-63）。

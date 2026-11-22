# FR-SV-01 ランタイム画像の Scene View 表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、3.4 節）、Q-VP-02（Per-Monitor V2、物理ピクセル）、Q-VP-03（ドラッグ中は ResizeBuffers を間引く）、Q-VP-07（子ウィンドウとして埋め込む）、U-13、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（起動、埋め込みウィンドウ。`ViewAttach{parentHwnd, 幅, 高さ, dpi}`、`ViewResize`、`ViewDetach`、`ViewReady`、`ViewLost`、`ViewFocus`、`DropOnView`）、D-EDT-04 の注記（HWND は値で渡してよい）、D-ENG-38、D-ENG-43、D-ENG-51、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 から作った。FR-RHI-01 の `Core/Window` と `RHI::SwapChain`、FR-EDT-01 の通信、FR-EDT-13 の起動の上に作る。

### 受け入れ条件（仕様書のまま）

1. リサイズを繰り返しても Debug Layer のエラーが 0（機械判定）。
2. 統合テスト: パネルの大きさを 50 回、DPI を 100% と 150% で変えて通知し、そのたびにランタイムに問い合わせたスワップチェーンの大きさが、パネルの大きさ × DPI 倍率と完全一致する。Debug Layer のエラーが 0。
3. UI 自動化: Scene View の子ウィンドウが存在し、外枠がパネルの外枠と ±1 画素で一致する。
4. 埋め込みの 4 点（U-13）: (1) ドッキング変更: UI 自動化で、フロート → 再ドック → タブ切替 → 非表示 → 再表示の前後で、子ウィンドウの HWND が同じ、`IsWindow` が真、`ViewDetach` が 0 回。(2) フォーカス: 順序（`ViewFocus` → ショートカット）を ViewModel の L1 で、実際のフォーカスを UI 自動化（Inspector のテキストボックスに入力 → Scene View をクリック → Ctrl+Z で、確定してから Undo される）で確かめる。(3) Project からのドラッグ＆ドロップ: ドロップ相当のメッセージの統合テストで判定し、実際のドラッグは最後の人の確認（L3）で見る。(4) ブレークポイントでの固まり: 最後の人の確認（L3）で見る。

4 点が満たせないときの対処の基準は 3.4 節（暫定値で進め、最後の人の確認で決める）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Window.h/.cpp`（変える） | `Window::CreateChild(parent_handle, width, height)`、`SetClientSize()` | 別プロセスの親の子ウィンドウ（`WS_CHILD` と `WS_VISIBLE`、枠なし）を W 版の API で作る（D-ENG-43）。親の HWND は `uint64_t` の値で受ける（D-EDT-04 の注記） |
| RHI | `RHI/SwapChain.h/.cpp`（変える） | `SwapChain::Resize(width, height)`、`GetWidth()`、`GetHeight()` | GPU の完了を待ち、バックバッファと RTV を放してから `ResizeBuffers` し、RTV を作り直す |
| Runtime.exe | `EditorView/ViewHost.h/.cpp`（置き場所は FR-EDT-07 の「確認したいこと」の 5） | `ViewHost` | `ViewAttach` / `ViewDetach` / `ViewResize` を受ける。子ウィンドウはウィンドウスレッド（`SDEngine::StartThread`。D-ENG-38、D-ENG-51）で作り、スワップチェーンはメインスレッドで持つ。`ViewResize` はフレームの先頭で最新の 1 つだけを使う（Q-VP-03）。`ViewReady`、`ViewLost`（親が先に消えた、Present が失敗した）、`ViewFocus`（子ウィンドウがクリックかキーを受けた）を送る。`parentHwnd = 0` は単独のウィンドウ（`--no-embed`） |
| Runtime.exe | `EditorView/ViewDropTarget.h/.cpp` | `ViewDropTarget` | 子ウィンドウに OLE の `IDropTarget` を登録し（3.4 節の方式 A）、ドロップされたアセットの GUID と画素の座標を `DropOnView` で送る |
| Runtime.exe | `main.cpp`（変える）、`Runtime.manifest` | `--no-embed` | 単独のウィンドウで動かす引数（3.4 節の (4)）。マニフェストに Per-Monitor V2 を足す（Q-VP-02） |
| Editor.Core | `SceneView/SceneViewViewModel.cs` | `SDEngine.Editor.Core.SceneView.SceneViewViewModel` | パネルの大きさ（DIP）と DPI から物理ピクセルを出し、入れ物の HWND がそろい `RuntimeReady` を受けたら `ViewAttach` を送る。大きさの変化は最新だけを残して `ViewResize` で送る。つなぎ直したら `ViewAttach` を送り直す。送った `ViewAttach` と `ViewDetach` の回数を持つ |
| Editor.Core | `SceneView/IEditorFocus.cs` | `IEditorFocus.ReleaseFocus()` | `ViewFocus{focused: true}` を受けたら、WPF 側のフォーカスを外して入力を確定する。そのあとに届くショートカット（FR-EDT-07）は届いた順に処理する（受信は UI スレッドの 1 本の並び。Q-EDT-03） |
| Editor | `SceneView/SceneViewHost.cs` | `SceneViewHost : HwndHost` | `BuildWindowCore` で入れ物の子ウィンドウ（`WS_CHILD` と `WS_CLIPCHILDREN`）を作り、HWND と大きさ、DPI（`DpiChanged`）を ViewModel に渡す |
| Editor | `SceneView/WpfEditorFocus.cs`、`Panels/SceneViewPanel.xaml` | `WpfEditorFocus`、`SceneViewPanel` | `Keyboard.ClearFocus` と入れ物へのフォーカスの移動。パネルは上に WPF のツールバー（FR-SV-06 など）、下に `SceneViewHost`（Q-VP-05） |
| Editor | `app.manifest`（変える） | — | Per-Monitor V2（Q-VP-02） |

### 手順

1. `RHI::SwapChain::Resize` を作り、GPU のテスト（下の 1）を先に書く。
2. `Core/Window::CreateChild` と `ViewHost` を作る。ウィンドウスレッドを分ける（D-ENG-51）。C++ の単体テスト（下の 2）。
3. `SceneViewViewModel` と `IEditorFocus` を作る。C# のテスト（下の 3、4）を先に書く。
4. `SceneViewHost`、`SceneViewPanel` を作り、FR-EDT-04 の Scene の入れ物と替える。両方の exe を Per-Monitor V2 にする。
5. 統合テスト（下の 5）。スワップチェーンの大きさの問い合わせは「確認したいこと」の 2、GPU の要る起動は「確認したいこと」の 1。
6. UI 自動化（下の 6、7）。テストから `ViewDetach` の回数を読む方法は「確認したいこと」の 4。フォーカスの UI 自動化は Inspector のテキストボックス（FR-INS-03）ができてから足す（「確認したいこと」の 6）。
7. `ViewDropTarget` を作り、C++ の単体テストとドロップの統合テスト（下の 8）を書く。
8. `--no-embed` を作る。ブレークポイントで止めたときの様子は記録し、最後の人の確認（L3）に回す。
9. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```cpp
// 1. Tests/Runtime.Tests/RHI/SwapChainResizeTests.cpp（受け入れ条件 1。GPU を使う）
TEST_CASE("resizing a child window swap chain 50 times leaves no debug layer messages")
{
    auto device = SDEngine::RHI::Device::Create({.enable_debug_layer = true});
    auto parent = SDEngine::Window::Create("parent", 640, 360);                 // テストのプロセスの中の親
    auto child = SDEngine::Window::CreateChild((*parent)->GetHandleValue(), 320, 180);
    auto swap_chain = SDEngine::RHI::SwapChain::Create(**device, **child);
    for (const auto& [index, size] : std::views::enumerate(TestSizes::Fifty()))
    {
        REQUIRE((*swap_chain)->Resize(size.width, size.height).has_value());
        CHECK((*swap_chain)->GetWidth() == size.width);
        CHECK((*swap_chain)->GetHeight() == size.height);
    }
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// 2. Tests/Runtime.Tests/EditorView/ViewHostTests.cpp
TEST_CASE("only the newest ViewResize in a frame is applied")
{
    FakeSwapChain swap_chain;
    ViewHost host(swap_chain);
    host.Enqueue(ViewResize{.width = 100, .height = 100});
    host.Enqueue(ViewResize{.width = 200, .height = 120});
    host.BeginFrame();
    CHECK(swap_chain.resize_count == 1);
    CHECK(swap_chain.width == 200);
}
```

```csharp
// 3. Tests/Editor.Tests/SceneView/SceneViewViewModelTests.cs
[Theory]
[InlineData(96, 800, 600, 800, 600)]
[InlineData(144, 800, 600, 1200, 900)]
public void ResizeSendsPhysicalPixels(int dpi, double width, double height, int expectedWidth, int expectedHeight)
{
    var channel = new FakeRuntimeChannel(connected: true);
    var view = new SceneViewViewModel(new SelectionService(), channel);
    view.OnHostReady(hwnd: 0x1234, width, height, dpi);
    view.OnRuntimeReady();
    var attach = channel.LastSent<ViewAttach>();
    Assert.Equal((expectedWidth, expectedHeight), (attach.Width, attach.Height));
}

[Fact]
public void ManySizeChangesSendOnlyTheNewest() { /* 10 回変えて 1 回だけ流す → 最後の大きさの ViewResize が 1 つ */ }

// 4. Tests/Editor.Tests/SceneView/FocusOrderTests.cs（受け入れ条件 4 の (2) の順序）
[Fact]
public void ViewFocusCommitsTheTextBeforeTheShortcutRuns()
{
    var log = new List<string>();
    var focus = new FakeEditorFocus(onRelease: () => log.Add("commit"));
    var router = TestRouters.WithSceneView(focus, undo: () => log.Add("undo"));
    router.Deliver(new ViewFocus { Focused = true });
    router.Deliver(new Shortcut { Chord = "Ctrl+Z" });
    Assert.Equal(["commit", "undo"], log);
}
```

```csharp
// 5. 統合テスト（受け入れ条件 2）: 50 通りの大きさ × DPI 96 と 144 を ViewResize で送り、そのたびにスワップチェーンの大きさを問い合わせて完全一致。
//    最後に Stats の Debug Layer のエラー数が 0。
// 6. Tests/Editor.UiTests/SceneViewUiTests.cs（受け入れ条件 3）: 入れ物の中にランタイムの子ウィンドウがあり、外枠の差が ±1 画素以内。
// 7. 同（受け入れ条件 4 の (1)）: フロート → 再ドック → タブ切替 → 非表示 → 再表示 のあと、HWND が同じ、IsWindow が真、ViewDetach が 0 回。
// 8. Tests/Runtime.Tests/EditorView/ViewDropTargetTests.cpp: GUID の文字列を入れた IDataObject を作って Drop を直接呼ぶ → DropOnView に GUID と子ウィンドウの画素の座標。
//    統合テストで、DropOnView がエディタの受け手に届く（エディタでの配置は 05 の FR-PLC-02）。
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. リサイズで Debug Layer 0 | `SwapChainResizeTests`（GPU）と統合テストの Debug Layer の数 | `Build/test-log.txt` |
| 2. 大きさが完全一致 | 統合テスト（下の「確認したいこと」の 1、2 が決まってから） | `Build/test-log.txt` |
| 3. 子ウィンドウと外枠 ±1 画素 | `SceneViewUiTests` | `Build/test-log.txt` |
| 4 の (1) ドッキング変更 | `SceneViewUiTests`。作り直しが起きたら操作を記録し、HWND の渡し直しで対処して進む（3.4 節） | `Build/test-log.txt`、記録 |
| 4 の (2) フォーカス | `FocusOrderTests`（順序）と UI 自動化（FR-INS-03 のあと） | `Build/test-log.txt` |
| 4 の (3) ドラッグ＆ドロップ | `ViewDropTargetTests` とドロップの統合テスト。実際のドラッグは最後の人の確認（L3） | `Build/test-log.txt` |
| 4 の (4) ブレークポイント | `--no-embed` を用意し、最後の人の確認（L3） | 記録 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- Scene View にランタイムの絵が出ていることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- [実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 1〜4、6: `Keyboard.ClearFocus` で WPF のフォーカスが外れるか、子ウィンドウの `IDropTarget` に WPF の `DoDragDrop` のデータが届くか（届かなければ方式 C、両方だめなら代わりの手段にして R-15 に記録）、HWND を別プロセスの親にできるか、親が先に消えたときの後始末、ブレークポイントでの固まり方。
- AvalonDock でフロートと再ドックをしたとき、`HwndHost` の `DestroyWindowCore` が呼ばれるか。呼ばれるなら、作り直した入れ物の HWND を `ViewAttach` で渡し直す（3.4 節の (1)）。
- エディタとランタイムの DPI の扱い（どちらも Per-Monitor V2）が別プロセスの親子で食い違わないか。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **受け入れ条件 2 の統合テストを GPU ありで動かすか（docs の食い違い）。** [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節は統合テストを `--null-render`（GPU を使わない）で動かすと書くが、スワップチェーンの大きさと Debug Layer のエラー数は GPU が無いと確かめられない。おすすめ: この統合テストだけ GPU と Debug Layer を有効にして起動する。
2. **スワップチェーンの大きさの問い合わせ。** メッセージの一覧（C §3 が初版）に無い。おすすめ: 問い合わせ `QueryView{viewId}` を足し、応答はスワップチェーンの幅と高さ、子ウィンドウの HWND、受けた DPI。
3. **DIP から物理ピクセルへの丸め。** 150% で奇数の大きさは端数が出る。おすすめ: 四捨五入。テストのパネルの大きさは偶数にして、丸めに頼らない値で確かめる。
4. **UI 自動化のテストから、エディタの中の値（送った `ViewDetach` の回数）を読む方法。** FR-SV-03 のカメラも同じ。おすすめ: Scene View の入れ物の `AutomationProperties.ItemStatus` に、`attach=1;detach=0` の形で出す。
5. **入れ物のウィンドウを作る Win32 の呼び出し（P/Invoke）。** 21 §1 は「P/Invoke と C++/CLI を作らない」と書くが、これはランタイムとのつなぎ方の話。おすすめ: `HwndHost` の入れ物を user32 の P/Invoke で作るのは当たらない、と読む（FR-EDT-13 の「確認したいこと」の 4 と同じ問い）。
6. **フォーカスの UI 自動化に要る Inspector の入力欄が、この表より後にあること（順番の食い違い）。** おすすめ: 受け入れ条件 4 の (2) の UI 自動化は、Inspector の数値の入力（FR-INS-03）ができてから足して判定する。それまでは「実装済み・未検証」にし、補足に理由を書く。

# FR-SV-01 ランタイム画像の Scene View 表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、3.4 節）、Q-VP-02（Per-Monitor V2、物理ピクセル）、Q-VP-03（ドラッグ中は ResizeBuffers を間引く）、Q-VP-07（子ウィンドウとして埋め込む）、U-13、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（起動、埋め込みウィンドウ。`ViewAttach{parentHwnd, 幅, 高さ, dpi}`、`ViewResize`、`ViewDetach`、`ViewReady`、`ViewLost`、`ViewFocus`、`DropOnView`）、D-EDT-04 の注記（HWND は値で渡してよい）、D-EDT-16（`QueryView{viewId}`）、D-EDT-17 の (2)（OS の API には P/Invoke を使ってよい）、D-TST-10（描いた結果を確かめる統合テストは GPU を使ってよい）、D-ENG-38、D-ENG-43、D-ENG-51、D-ENG-52（ランタイム側は `Runtime/EditorLink/`、エディタは `SceneView/`）、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 から作った。FR-RHI-01 の `Core/Window` と `RenderHardwareInterface::SwapChain`、FR-EDT-01 の通信、FR-EDT-13 の起動、FR-EDT-08 の `UndoCommands`、FR-INS-03 の数値の欄の上に作る（どれも表で前にある）。

**Ctrl+Z の最小の転送（D-PH-17）:** 受け入れ条件 4 の (2) は、Scene View の子ウィンドウが受けた Ctrl+Z がエディタのショートカットとして届くことが要る。ショートカットの全体（11 個のキー、`ShortcutFilter`、`ShortcutMap`）は表で後ろの「Unity 互換のショートカット」（FR-EDT-07）が持つが、この要件で Ctrl+Z だけの最小の形を作り、自分の番で確かめ終える。ランタイムは子ウィンドウが受けた Ctrl+Z を `Shortcut{chord: "Ctrl+Z"}` で返し、エディタは最小の `ShortcutDispatcher` で FR-EDT-08 の `UndoCommands` の Undo を呼ぶ。F の転送は FR-SV-03 で、ほかのキーと入力の分類は FR-EDT-07 で広げる。

### 受け入れ条件（仕様書のまま）

1. リサイズを繰り返しても Debug Layer のエラーが 0（機械判定）。
2. 統合テスト: パネルの大きさを 50 回、DPI を 100% と 150% で変えて通知し、そのたびにランタイムに `QueryView{viewId}` で問い合わせたスワップチェーンの大きさ（物理ピクセル）が、パネルの大きさ × DPI 倍率と完全一致する。Debug Layer のエラーが 0。
3. UI 自動化: Scene View の子ウィンドウが存在し、外枠がパネルの外枠と ±1 画素で一致する。
4. 埋め込みの 4 点（U-13）: (1) ドッキング変更: UI 自動化で、フロート → 再ドック → タブ切替 → 非表示 → 再表示の前後で、子ウィンドウの HWND が同じ、`IsWindow` が真、`ViewDetach` が 0 回。(2) フォーカス: 順序（`ViewFocus` → ショートカット）を ViewModel の L1 で、実際のフォーカスを UI 自動化（Inspector のテキストボックスに入力 → Scene View をクリック → Ctrl+Z で、確定してから Undo される）で確かめる。(3) Project からのドラッグ＆ドロップ: ドロップ相当のメッセージの統合テストで判定し、実際のドラッグは最後の人の確認（L3）で見る。(4) ブレークポイントでの固まり: 最後の人の確認（L3）で見る。

4 点が満たせないときの対処の基準は 3.4 節（暫定値で進め、最後の人の確認で決める）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Window.h/.cpp`（変える） | `Window::CreateChild(parent_handle, width, height)`、`SetClientSize()` | 別プロセスの親の子ウィンドウ（`WS_CHILD` と `WS_VISIBLE`、枠なし）を W 版の API で作る（D-ENG-43）。親の HWND は `uint64_t` の値で受ける（D-EDT-04 の注記） |
| RenderHardwareInterface | `RenderHardwareInterface/SwapChain.h/.cpp`（変える） | `SwapChain::Resize(width, height)`、`GetWidth()`、`GetHeight()` | GPU の完了を待ち、バックバッファと RTV を放してから `ResizeBuffers` し、RTV を作り直す |
| EditorLink | `Runtime/EditorLink/ViewHost.h/.cpp` | `SDEngine::EditorLink::ViewHost` | `ViewAttach` / `ViewDetach` / `ViewResize` を受ける。子ウィンドウはウィンドウスレッド（`SDEngine::StartThread`。D-ENG-38、D-ENG-51）で作り、スワップチェーンはメインスレッドで持つ。`ViewResize` はフレームの先頭で最新の 1 つだけを使う（Q-VP-03）。`ViewReady`、`ViewLost`（親が先に消えた、Present が失敗した）、`ViewFocus`（子ウィンドウがクリックかキーを受けた）を送る。`parentHwnd = 0` は単独のウィンドウ（`--no-embed`） |
| EditorLink | `Runtime/EditorLink/ViewHost.cpp` | `QueryView` の応答 | `QueryView{viewId}` に、スワップチェーンの幅と高さ（物理ピクセル）を返す（D-EDT-16） |
| EditorLink | `Runtime/EditorLink/ViewDropTarget.h/.cpp` | `ViewDropTarget` | 子ウィンドウに OLE の `IDropTarget` を登録し（3.4 節の方式 A）、ドロップされたアセットの GUID と画素の座標を `DropOnView` で送る |
| Runtime.exe | `main.cpp`（変える）、exe のマニフェスト | `--no-embed` | 単独のウィンドウで動かす引数（3.4 節の (4)）。マニフェストに Per-Monitor V2 を足す（Q-VP-02） |
| Editor.Core | `SceneView/SceneViewViewModel.cs` | `SDEngine.Editor.Core.SceneView.SceneViewViewModel` | パネルの大きさ（DIP）と DPI から物理ピクセルを出し（四捨五入）、入れ物の HWND がそろい `RuntimeReady` を受けたら `ViewAttach` を送る。大きさの変化は最新だけを残して `ViewResize` で送る。つなぎ直したら `ViewAttach` を送り直す。送った `ViewAttach` と `ViewDetach` の回数を持ち、`StatusText`（`attach=1;detach=0`）で出す |
| EditorLink | `Runtime/EditorLink/ViewHost.cpp`（同上） | Ctrl+Z の転送 | 子ウィンドウが Ctrl+Z のキーを受けたら、`ViewFocus` のあとに `Shortcut{chord: "Ctrl+Z"}` を送る（最小の形。D-PH-17）。`Shortcut` のメッセージはここで登録する（21 3.4 節）。入力の型（`Core/Input`）は FR-SV-03、キーの分類（`ShortcutFilter`）は FR-EDT-07 で作り、この転送をその上に載せ替える |
| Editor.Core | `SceneView/IEditorFocus.cs` | `IEditorFocus.ReleaseFocus()` | `ViewFocus{focused: true}` を受けたら、WPF 側のフォーカスを外して入力を確定する。そのあとに届くショートカットは届いた順に処理する（受信は UI スレッドの 1 本の並び。Q-EDT-03） |
| Editor.Core | `Shortcuts/ShortcutDispatcher.cs` | `SDEngine.Editor.Core.Shortcuts.ShortcutDispatcher` | 最小の形（D-PH-17）: `Shortcut` メッセージ（FR-EDT-03 の `RuntimeEventRouter` から受け取る）のうち `Ctrl+Z` だけを FR-EDT-08 の `UndoCommands` の Undo につなぐ。知らない `chord` は無視してログに書く。11 個の表（`ShortcutMap`）は FR-EDT-07 で足す |
| Editor | `SceneView/SceneViewHost.cs` | `SceneViewHost : HwndHost` | `BuildWindowCore` で入れ物の子ウィンドウ（`WS_CHILD` と `WS_CLIPCHILDREN`）を user32 の P/Invoke で作り（D-EDT-17 の (2)）、HWND と大きさ、DPI（`DpiChanged`）を ViewModel に渡す。`AutomationProperties.ItemStatus` に ViewModel の `StatusText` を結ぶ |
| Editor | `SceneView/WpfEditorFocus.cs`、`SceneView/SceneViewPanel.xaml` | `WpfEditorFocus`、`SceneViewPanel` | `Keyboard.ClearFocus` と入れ物へのフォーカスの移動。パネルは上に WPF のツールバー（FR-SV-03、FR-SV-06 など）、下に `SceneViewHost`（Q-VP-05）。`[EditorPanel]` で登録する（FR-EDT-11） |
| Editor | `app.manifest`（変える） | — | Per-Monitor V2（Q-VP-02） |

### 手順

1. `RenderHardwareInterface::SwapChain::Resize` を作り、GPU のテスト（下の 1）を先に書く。
2. `Core/Window::CreateChild` と `ViewHost` を作る。ウィンドウスレッドを分ける（D-ENG-51）。C++ の単体テスト（下の 2）。
3. `SceneViewViewModel`、`IEditorFocus`、最小の `ShortcutDispatcher` と、ランタイムの Ctrl+Z の転送を作る。C# のテスト（下の 3、4）を先に書く。
4. `SceneViewHost`、`SceneViewPanel` を作り、FR-EDT-04 の Scene の入れ物と替える。両方の exe を Per-Monitor V2 にする。
5. `QueryView` を作り、統合テスト（下の 5）を書く。Runtime.exe は GPU と Debug Layer を有効にして起動する（D-TST-10。GPU が無ければ理由を付けて SKIP）。
6. UI 自動化（下の 6、7、9）。`ViewDetach` の回数は入れ物の `ItemStatus` から読む。
7. `ViewDropTarget` を作り、C++ の単体テストとドロップの統合テスト（下の 8）を書く。
8. `--no-embed` を作る。ブレークポイントで止めたときの様子は記録し、最後の人の確認（L3）に回す。
9. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```cpp
// 1. Tests/Runtime.Tests/RenderHardwareInterface/SwapChainResizeTests.cpp（受け入れ条件 1。GPU を使う）
TEST_CASE("resizing a child window swap chain 50 times leaves no debug layer messages")
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    auto parent = SDEngine::Window::Create("parent", 640, 360);                 // テストのプロセスの中の親
    auto child = SDEngine::Window::CreateChild((*parent)->GetHandleValue(), 320, 180);
    auto swap_chain = SDEngine::RenderHardwareInterface::SwapChain::Create(**device, **child);
    for (const auto& [index, size] : std::views::enumerate(TestSizes::Fifty()))
    {
        REQUIRE((*swap_chain)->Resize(size.width, size.height).has_value());
        CHECK((*swap_chain)->GetWidth() == size.width);
        CHECK((*swap_chain)->GetHeight() == size.height);
    }
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// 2. Tests/Runtime.Tests/EditorLink/ViewHostTests.cpp
TEST_CASE("only the newest ViewResize in a frame is applied")
{
    FakeSwapChain swap_chain;
    SDEngine::EditorLink::ViewHost host(swap_chain);
    host.Enqueue(ViewResize{.width = 100, .height = 100});
    host.Enqueue(ViewResize{.width = 200, .height = 120});
    host.BeginFrame();
    CHECK(swap_chain.resize_count == 1);
    CHECK(swap_chain.width == 200);
    CHECK(host.AnswerQueryView().width == 200);       // QueryView の応答
}
```

```csharp
// 3. Tests/Editor.Tests/SceneView/SceneViewViewModelTests.cs
[Theory]
[InlineData(96, 800, 600, 800, 600)]
[InlineData(144, 800, 600, 1200, 900)]
[InlineData(144, 801, 601, 1202, 902)]   // 端数は四捨五入（1201.5 → 1202、901.5 → 902）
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

[Fact]
public void StatusTextCountsAttachAndDetach() { /* Attach 1 回 → "attach=1;detach=0" */ }

// 4. Tests/Editor.Tests/SceneView/FocusOrderTests.cs（受け入れ条件 4 の (2) の順序）
[Fact]
public void ViewFocusCommitsTheTextBeforeTheShortcutRuns()
{
    var log = new List<string>();
    var focus = new FakeEditorFocus(onRelease: () => log.Add("commit"));
    var router = TestRouters.WithSceneView(focus, onShortcut: _ => log.Add("shortcut"));
    router.Deliver(new ViewFocus { Focused = true });
    router.Deliver(new Shortcut { Chord = "Ctrl+Z" });
    Assert.Equal(["commit", "shortcut"], log);
}
```

```csharp
// 5. Tests/Editor.UiTests/SceneView/ViewResizeIntegrationTests.cs（受け入れ条件 1、2。GPU と Debug Layer。D-TST-10）
//    偶数の 50 通りの大きさ × DPI 96 と 144 を ViewResize で送り、そのたびに QueryView で大きさを問い合わせて完全一致。
//    最後に Stats の Debug Layer のエラー数が 0。
// 6. Tests/Editor.UiTests/SceneView/SceneViewUiTests.cs（受け入れ条件 3）: 入れ物の中にランタイムの子ウィンドウがあり、外枠の差が ±1 画素以内。
// 7. 同（受け入れ条件 4 の (1)）: フロート → 再ドック → タブ切替 → 非表示 → 再表示 のあと、HWND が同じ、IsWindow が真、
//    入れ物の ItemStatus が "attach=1;detach=0"。
// 8. Tests/Runtime.Tests/EditorLink/ViewDropTargetTests.cpp: GUID の文字列を入れた IDataObject を作って Drop を直接呼ぶ → DropOnView に GUID と子ウィンドウの画素の座標。
//    統合テストで、DropOnView がエディタの受け手に届く（エディタでの配置は FR-PLC-02）。
// 9. Tests/Editor.UiTests/SceneView/SceneViewFocusUiTests.cs（受け入れ条件 4 の (2) の実際のフォーカス）:
//    Inspector の数値欄に入力 → 子ウィンドウをクリック → Ctrl+Z → 入力した値が確定してから、その値が Undo で戻る。
```

- 受け入れ条件 4 の (2) の UI 自動化（下の 9）は、この要件の Ctrl+Z の最小の転送で、この要件の番で判定する（D-PH-17）。FR-EDT-07 で転送を `ShortcutFilter` に載せ替えたあとも、同じテストが通ることを FR-EDT-07 で確かめる。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. リサイズで Debug Layer 0 | `SwapChainResizeTests`（GPU）と統合テストの Debug Layer の数 | `Build/test-log.txt` |
| 2. 大きさが完全一致 | `ViewResizeIntegrationTests`（GPU、`QueryView`） | `Build/test-results.txt`、`Build/test-log.txt` |
| 3. 子ウィンドウと外枠 ±1 画素 | `SceneViewUiTests` | 同上 |
| 4 の (1) ドッキング変更 | `SceneViewUiTests`。作り直しが起きたら操作を記録し、HWND の渡し直しで対処して進む（3.4 節） | 同上、記録 |
| 4 の (2) フォーカス | `FocusOrderTests`（順序）と `SceneViewFocusUiTests`（実際のフォーカス。Ctrl+Z の最小の転送） | `Build/test-log.txt`、`Build/test-results.txt` の UI 自動化の行 |
| 4 の (3) ドラッグ＆ドロップ | `ViewDropTargetTests` とドロップの統合テスト。実際のドラッグは最後の人の確認（L3） | `Build/test-log.txt` |
| 4 の (4) ブレークポイント | `--no-embed` を用意し、最後の人の確認（L3） | 記録 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- Scene View にランタイムの絵が出ていることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- [実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 1〜4、6: `Keyboard.ClearFocus` で WPF のフォーカスが外れるか、子ウィンドウの `IDropTarget` に WPF の `DoDragDrop` のデータが届くか（届かなければ方式 C、両方だめなら代わりの手段にして R-15 に記録）、HWND を別プロセスの親にできるか、親が先に消えたときの後始末、ブレークポイントでの固まり方。
- AvalonDock でフロートと再ドックをしたとき、`HwndHost` の `DestroyWindowCore` が呼ばれるか。呼ばれるなら、作り直した入れ物の HWND を `ViewAttach` で渡し直す（3.4 節の (1)）。
- エディタとランタイムの DPI の扱い（どちらも Per-Monitor V2）が別プロセスの親子で食い違わないか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件 2 の統合テストは、Runtime.exe を GPU と Debug Layer を有効にして起動する。GPU が使えない環境では理由を付けて SKIP にする（D-TST-10）。
2. スワップチェーンの大きさは、問い合わせ `QueryView{viewId}` で取る。応答はスワップチェーンの幅と高さ（物理ピクセル。D-EDT-16）。
3. DIP から物理ピクセルへの丸めは四捨五入。テストの大きさは偶数にして、丸めに頼らない値で確かめる（丸めそのものは L1 で確かめる）。
4. UI 自動化から送った `ViewDetach` の回数を読むのは、Scene View の入れ物の `AutomationProperties.ItemStatus`（`attach=1;detach=0` の形）。FR-SV-03 のカメラも同じ方法。
5. 入れ物のウィンドウを user32 の P/Invoke で作るのは、21 §1 の「P/Invoke を作らない」に当たらない（D-EDT-17 の (2)）。
6. フォーカスの UI 自動化（受け入れ条件 4 の (2)）は、この要件で判定する。Inspector の数値の入力（FR-INS-03）と Undo（FR-EDT-08）は表で前にある。子ウィンドウから Ctrl+Z を届ける部分は、この要件で Ctrl+Z だけの最小の転送を作り、FR-EDT-07 が広げる（D-PH-17。「FR-EDT-07 まで実装済み・未検証」は取りやめた）。

# FR-DBG-08 PIX キャプチャボタン

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §1 の「PIX の位置づけ」、§2、§4 の S-07 の上の行）、[40_検証](../../仕様書/品質/40_検証.md)（PIX の行、起動の引数の `--pix`）、U-03-3（PIX は任意）、U-15（PIX は着手前に用意する）、D-EDT-16（`--pix`）、D-ENG-52（`Build/Captures/`、`Runtime/EditorLink/`、エディタの `Debugger/`）、[libraries](../../rules/libraries.md)（WinPixEventRuntime）から作った。名前は 03 の作業の計画（`RenderingDebuggerViewModel`、`RenderingDebuggerPanel`、`DebugPanelService`、`EditorSession`、`ChildProcess.h`）と 02 の FR-RG-05（`GpuMarkers`）に合わせた。

### 受け入れ条件（仕様書のまま）

PIX がある環境でキャプチャファイルが作れる。PIX が無い環境ではスキップ（U-03-3）。PIX の GPU キャプチャ用の DLL（`WinPixGpuCapturer.dll`）が PIX のインストール先に見つかるときだけ実行し、ボタンのコマンドで次のフレームをキャプチャして、10 秒以内に、サイズが 0 より大きい `.wpix` ができる。PIX が無い環境では SKIP と結果に書き、PASS に数えない。「キャプチャを要求」の状態を作るところは、PIX が無くても ViewModel テストで確かめる。PIX は着手前に用意する（U-15）ので、「検証済み」は PIX がある環境での実行を根拠にする

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/PixCapture.h/.cpp` | `SDEngine::RenderHardwareInterface::PixCapture` | `LoadCapturer()`: PIX のインストール先から `WinPixGpuCapturer.dll` を探して読み込む。D3D12 のデバイスを作る前に呼ぶ（`Device::Create` より前。呼ぶ順は `SDEngine::Check` で止める）。見つからなければ「使えない」（`IsAvailable() == false`）を返す。`RequestCapture(path)`: 次のフレームのキャプチャを要求する。`OnFrameBegin()` / `OnFrameEnd()`: 要求があればそのフレームの前後でキャプチャを始めて終える。WinPixEventRuntime の API を使う |
| RenderHardwareInterface | `RenderHardwareInterface/PixCapture.cpp` | `MakeCaptureFileName()` | `Build/Captures/<日時>.wpix`（D-ENG-52。日時はローカル時刻の `yyyyMMdd-HHmmss`、同じ秒に 2 回撮ったら `-2` を足す） |
| Runtime.exe | `Runtime/Runtime/main.cpp`（足す） | `--pix` | 起動の引数 `--pix`（D-EDT-16）を受けたら、デバイスを作る前に `PixCapture::LoadCapturer()` を呼ぶ。毎フレームの最初と最後で `OnFrameBegin()` / `OnFrameEnd()` を呼ぶ。ヘッドレス実行で 1 フレーム目をキャプチャする引数を足す（名前は 40_検証 の注に足す。テストが使う） |
| EditorLink | `Runtime/EditorLink/` のメッセージの適用（足す） | — | キャプチャの要求を受け、次のフレームの始めで `PixCapture::RequestCapture` に渡す。PIX が使えるか（`IsAvailable()`）と、書いたファイルの名前をエディタに返す（D-ENG-52）。メッセージは決めたこと 3（`CapturePix`、`PixStatus`、`PixCaptured`） |
| Editor.Core | `Debugger/RenderingDebuggerToolbarViewModel.cs` | `SDEngine.Editor.Core.Debugger.RenderingDebuggerToolbarViewModel` | S-07 の上の行の Capture (PIX) のボタンのコマンド（`CapturePixCommand`）。押すと「キャプチャを要求」の状態（`IsCaptureRequested`）にし、ランタイムへコマンドを送る。ランタイムが「使えない」を返したとき、または接続していないときは無効（`CanExecute == false`）。キャプチャのファイルができたと返ってきたら状態を戻す。上の行の入れ物はこの要件で作り、置くのは Capture (PIX) だけ（決めたこと 5） |
| Editor.Core | `RuntimeProcess/RuntimeLaunchSettings.cs`（ランタイムの起動の設定に足す） | `UsePix` | ランタイムを `--pix` 付きで起動するかの設定。Auto / On / Off で、既定は Auto（決めたこと 4） |
| Editor | `Debugger/RenderingDebuggerPanel.xaml`（FR-DBG-01 で作ったものに足す） | 上の行の Capture (PIX) ボタン | S-07 の上の行。AutomationId は `RenderingDebugger.CapturePix` |
| テスト | `Tests/Editor.Tests/Debugger/PixCaptureCommandTests.cs` | — | ボタンのコマンドで「キャプチャを要求」の状態になり、メッセージが 1 件出ることと、使えないときに無効になることを確かめる（L1。PIX が無くても動く） |
| テスト | `Tests/Runtime.Tests/RenderHardwareInterface/PixCaptureTests.cpp` | — | DLL が見つかるときだけ、次のフレームをキャプチャして 10 秒以内に `Build/Captures/` に `.wpix`（サイズ > 0）ができることを確かめる。見つからなければ SKIP（理由付き） |
| テスト | `Tests/RunTests.bat`（変える） | PIX の行 | 上の C++ のテストの結果を、PASS / FAIL / SKIP（理由付き。PASS に数えない）の 1 行で出す。ASCII だけで書く（[batch-files](../../rules/batch-files.md)） |

- PIX のマーカー（FR-RG-05 の `GpuMarkers`）とは別。マーカーは WinPixEventRuntime で常に出す。
- エディタの中のフォルダは機能ごと（`Debugger/`）にする（D-ENG-52）。
- `Build/` は Git に入らない。

### 手順

1. `PixCapture` の、DLL を探す部分と「使えない」を返す部分を作る。PIX の無い環境でも通るテストを先に書く（下の 1 の前半）。
2. キャプチャの要求とファイルの書き出しを作る。`PixCaptureTests` を通す（下の 1。PIX がある環境で）。
3. Runtime.exe に `--pix` と、ヘッドレスで 1 フレーム目をキャプチャする引数を足す。
4. `RenderingDebuggerToolbarViewModel` を作る。テストを先に書く（下の 2）。
5. エディタとランタイムのメッセージ（決めたこと 3）を足し、`RenderingDebuggerPanel.xaml` の上の行にボタンを置く。
6. `RunTests.bat` に PIX の行を足す。PIX がある開発機で PASS、PIX の DLL を見つからなくした状態（探す場所を引数で替える）で SKIP になることを確かめる。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderHardwareInterface/PixCaptureTests.cpp
// D3D12 のデバイスを作る前に DLL を読む必要があるので、子プロセスのテスト（ChildProcess.h）で行う。
TEST_CASE("PIX capture writes a non-empty .wpix within 10 seconds")
{
    if (!SDEngine::RenderHardwareInterface::PixCapture::FindCapturerPath())
    {
        MESSAGE("SKIP: WinPixGpuCapturer.dll was not found");  // RunTests.bat は SKIP（PASS に数えない）として数える
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    const ChildProcessResult result = RunRuntime({"--pix", "--scene", "test_triangle", "--frames", "2", "--pix-capture"});
    REQUIRE(result.exit_code == 0);
    const auto capture = FindNewestFile(CapturesDirectory(), ".wpix");
    REQUIRE(capture.has_value());
    CHECK(std::filesystem::file_size(*capture) > 0);
    CHECK(std::chrono::steady_clock::now() - start <= std::chrono::seconds(10));
}

TEST_CASE("PixCapture reports unavailable when the capturer is not found")
{
    // 探す場所を空のフォルダに替えて LoadCapturer() を呼ぶと IsAvailable() が false で、RequestCapture は何もしない
}
```

```csharp
// Tests/Editor.Tests/Debugger/PixCaptureCommandTests.cs
[Fact]
public void Capture_button_requests_a_capture_and_sends_one_message()
{
    var runtime = new FakeRuntimeChannel { PixAvailable = true };
    var toolbar = new RenderingDebuggerToolbarViewModel(runtime);
    toolbar.CapturePixCommand.Execute(null);
    Assert.True(toolbar.IsCaptureRequested);
    Assert.Single(runtime.Sent);
}

[Fact]
public void Capture_button_is_disabled_when_pix_is_unavailable()
{
    var toolbar = new RenderingDebuggerToolbarViewModel(new FakeRuntimeChannel { PixAvailable = false });
    Assert.False(toolbar.CapturePixCommand.CanExecute(null));
}
```

- 引数の名前は `--pix-capture` にした。1 フレーム目は Debug Layer のメッセージ（ID 1422）が出るため、2 フレーム目をキャプチャする（D-EDT-32。impl/06 edb5543）。40_検証 の起動の引数の注に足す。
- 10 秒は、ランタイムを起動してから `.wpix` ができるまでを測る（子プロセスの起動を含む。ボタンを押してからの時間より長く測るので、条件より厳しい）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| PIX がある環境で 10 秒以内に `.wpix`（サイズ > 0）ができる | `PixCaptureTests` を `RunTests.bat` から実行する。DLL が見つかるときだけ実行し、ファイルの有無、サイズ、かかった時間を記録する。PIX は着手前に用意してあるので（U-15）、開発機で PASS することを「検証済み」の根拠にする | `Build/test-results.txt` の PIX の行（PASS か SKIP と理由）と、`Build/Captures/` の `.wpix` の名前とサイズ |
| PIX が無い環境では SKIP と書き、PASS に数えない | DLL の探す場所を空のフォルダに替えて同じテストを実行し、SKIP と理由が結果に出て、PASS の数に入らないことを確かめる | `Build/test-results.txt` の該当行 |
| 「キャプチャを要求」の状態は ViewModel テストで確かめる | `PixCaptureCommandTests`（L1） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer | `--pix` を付けたときも、エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）、パスごとの PIX マーカーとタイムスタンプ（FR-RG-05）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、子プロセスのテスト（FR-TST-02 の `ChildProcess.h`）
- エディタとランタイムの接続（FR-EDT-01）、ランタイムの起動（エディタがランタイムを起動する仕組み）
- PIX の導入（利用者が着手前に用意する。U-15）

### 実装で確かめること

- WinPixEventRuntime の今の版にある、GPU キャプチャの API（`PIXLoadLatestWinPixGpuCapturerLibrary`、`PIXGpuCaptureNextFrames`、または `PIXBeginCapture` / `PIXEndCapture`）。使える方を使い、[libraries](../../rules/libraries.md) の版と照らし合わせる。版を上げるときは libraries の手順に従う。
- PIX のインストール先の探し方（`%ProgramFiles%\Microsoft PIX\<版>\` の一番新しい版。Arm64 の DLL があるか）。
- `WinPixGpuCapturer.dll` を読んだ状態で Debug Layer と GPU-Based Validation が一緒に動くか。動かないときは、`--pix` のときの扱いを記録して報告する（Debug Layer のメッセージを抑制しない）。
- doctest のテストが SKIP したことを `RunTests.bat` が見分ける方法（doctest は SKIP を結果に持たないので、PIX のテストだけを別に実行し、SKIP の印の行か終了コードで見分ける。FR-TST-01 の終了コード 5 の SKIP の数え方にそろえる）。
- Editor.Core のランタイムの起動の設定の置き場所（03 でランタイムを起動するクラスの名前に合わせる。上の表の `RuntimeLaunchSettings` は仮の名前）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `WinPixGpuCapturer.dll` は、ランタイムを `--pix`（D-EDT-16）付きで起動したときだけ読み込む。エディタはその引数でランタイムを起動する設定を持ち、引数が無ければボタンを無効にする。
2. `.wpix` は `Build/Captures/` に、日時を名前にして書く（D-ENG-52）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: キャプチャは専用のメッセージで送り、`DebugSetWidget` のボタンのウィジェットは使わない。エディタからランタイムへの命令 `CapturePix{}`、ランタイムからエディタへのイベント `PixStatus{available}`（接続して型情報の照合が済んだときに 1 回送る）と `PixCaptured{ok, path, error}`（ファイルを書き終えたとき、または失敗したとき）。メッセージは C++ の 1 か所に登録し、C# は生成する（U-14）。理由: Capture (PIX) はパネルの外の上の行にあるので、パネルの登録（D-DBG-02）に混ぜずに済み、あとで上の行のほかの命令も同じ形で足せる。
4. 自己解決（D-PH-31）: `UsePix` は Auto / On / Off の 3 つの値の設定にし、既定は Auto（PIX のインストール先に `WinPixGpuCapturer.dll` が見つかるときだけ `--pix` を付ける）。設定はエディタの設定のフォルダ（`%LOCALAPPDATA%\SDEngine\Editor\`。`--settings-dir` で変えられる。D-ENG-52 (7)）の設定ファイルに持ち、設定の画面は作らない（Preferences は作らない。D-SCOPE-11）。理由: PIX のある開発機ではそのままボタンが使え、無い環境では今までどおりで、あとで画面を作るときも同じ値を出すだけで済む。
5. 自己解決（D-PH-31）: この要件で S-07 の上の行（`RenderingDebuggerToolbarViewModel` と XAML の行）を作り、置くのは Capture (PIX) だけにする。対象のカメラ、Live / Paused、Reset は、その値を使う要件ができたときに同じ ViewModel に足す（Live / Paused は今は Render Graph Viewer（FR-DBG-04）の中のまま）。足す要件が無いまま残ったものは、最後の人の確認で S-07 の図との違いとして挙げる。理由: 上の行の入れ物を先に作っておけば、ほかの要素はコマンドを 1 つずつ足すだけで済む。

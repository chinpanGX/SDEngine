# FR-PLAY-01 再生中の入力の受け取り

| 項目 | 内容 |
|---|---|
| まとまり | [11 再生中の操作](../11_再生中の操作.md) |
| 仕様書 | [31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) §2）、D-PLAY-01、Q-VP-07、D-ECS-06、D-ECS-09、D-EDT-16、D-ENG-37、D-ENG-43、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[coding-style](../../rules/coding-style.md) から作った。入力の型と並び（`Core/Input` の `InputEvent`、`InputQueue`）と、テストだけの命令 `InjectInput` は「Scene View のカメラ操作」（FR-SV-03）の作業の計画で作ったもの、子ウィンドウとビューの持ち方は「Game View」（FR-GV-01）の `ViewHost`、再生の状態は「再生と停止」（FR-TIME-01、FR-TIME-02）の `PlayController`、`PlayState`、システムの窓口は「システムの自己登録と毎フレーム実行」（FR-ECS-03）の `ISystem`、`SystemContext`、`SDENGINE_SYSTEM` に合わせた。

### 受け入れ条件（仕様書のまま）

1. CPU テスト: 停止中、一時停止中、フォーカスが無いときに入力を注入しても、システムが読む入力が空になる。
2. UI 自動化（FlaUI、L2。D-PH-10。[40_検証](../../仕様書/品質/40_検証.md)）の統合テストを 1 本置く: 再生中に Game View にフォーカスを置いて実際の 2 キーを送り、Clip Key Input を付けたエンティティの Current Clip が 1 になる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/InputCollector.h/.cpp` | `SDEngine::InputCollector` | Game View の `InputQueue`（FR-SV-03 の型）から取り出した `InputEvent` を、1 フレーム分の状態にまとめる。押されているキー（仮想キーコードの 256 ビットの集合）、そのフレームで押されたキー（同じ形）、マウスの移動量（画素、x と y の和）、右ボタン、ホイールの刻みの和、フォーカス（`FocusGained` / `FocusLost` の最後の値）。`Collect(std::span<const InputEvent>)` と `TakeFrame()`。固定の大きさの値だけを持ち、ヒープを確保しない（D-ENG-37） |
| Core | `Core/Input.h`（足す） | `InputEventType::FocusGained`、`FocusLost` | フォーカスの出入りを、入力の並びに同じ順で積む（決めたこと 3） |
| EditorLink | `Runtime/EditorLink/ViewHost.cpp`（足す） | Game View の子ウィンドウの入力 | Game View の子ウィンドウ（Q-VP-07）の `WndProc`（W 版。D-ENG-43）で、`WM_KEYDOWN`、`WM_KEYUP`、`WM_MOUSEMOVE`、`WM_RBUTTONDOWN` / `UP`、`WM_MOUSEWHEEL`、`WM_SETFOCUS`、`WM_KILLFOCUS` を、Game View の `InputQueue` に積む。Scene View と同じ作り（FR-SV-03）で、ビューごとに並びを分ける。左クリックで子ウィンドウにフォーカスを移す（`SetFocus`） |
| EditorLink | `Runtime/EditorLink/InputInjector.cpp`（足す） | — | `InjectInput{viewId, events}` の `viewId` が Game View のときは Game View の並びに入れる（`--test-mode` のときだけ。FR-SV-03 と同じ） |
| Scene | `Scene/PlayInput.h` | `SDEngine::Scene::PlayInput` | システムが読む入力の 1 フレーム分。`IsKeyDown(vk)`、`WasKeyPressed(vk)`、`mouse_delta`、`right_button`、`wheel_steps`、`has_focus`、`play_state`。`Clear()` で空にする。テストから値を直接入れられる（公開のフィールド） |
| Scene | `Scene/System.h`（足す） | `SystemContext::play_input` | `PlayInput*`。ランタイムが 1 つ持ち、毎フレーム `SystemContext` に入れて渡す（決めたこと 4） |
| Scene | `Scene/PlayInputSystem.h/.cpp` | `SDEngine::Scene::PlayInputSystem` | `SDENGINE_SYSTEM` で、段階は Initialization（D-ECS-06）、動く時の区別は `SystemRunMode::Always`（停止中も空にするため。D-ECS-09）。`InputCollector::TakeFrame()` の値を `PlayInput` に写す。`PlayState` が `Playing` でないとき、またはフォーカスが無いときは `Clear()` する。コマ送り（`FrameAdvance::is_step`。FR-TIME-01）の 1 フレームでは、そのフレームの入力を入れる |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | — | `InputCollector` と `PlayInput` を 1 つずつ持ち、フレームの先頭で Game View の並びを取り出して `Collect` し、`SystemContext` に `PlayInput` を入れる。入力のメッセージは通信に足さない（21_通信と同期） |
| テスト | `Tests/Runtime.Tests/Core/InputCollectorTests.cpp` | — | イベントの並びから 1 フレームの状態へのまとめ方 |
| テスト | `Tests/Runtime.Tests/Scene/PlayInputTests.cpp` | — | 受け入れ条件 1 |
| テスト | `Tests/Editor.UiTests/PlayInputTests.cs` | — | 受け入れ条件 2。本物の Editor.exe を起動し、再生、Game View へのフォーカス、2 キーの送信を FlaUI で行う。Current Clip は、クリップを替えたときにランタイムが出す情報のログの 1 行（FR-ANIM-04）を、Console（FR-EDT-12 の経路）で待って読む（D-EDT-16。通信のメッセージは足さない） |
| テストシーン | `Tests/Scenes/test_play_input.scene` | — | 同梱のモデル（エンティティの名前は `Character`。決めたこと 8）に Animator（Clips[0] アイドル、Clips[1] 歩行）と Clip Key Input を付け、メインカメラを 1 つ置く。受け入れ条件 2 と、FR-PLAY-02、FR-ANIM-04 の統合テストに使う（決めたこと 5） |

### 手順

1. `InputEventType` にフォーカスの 2 つを足し、`InputCollector` を作る。テストを先に書く（下の 1）。
2. `PlayInput` と `SystemContext::play_input` を足し、`PlayInputSystem` を作る。テストを先に書く（下の 2）。
3. `ViewHost` の Game View の子ウィンドウに入力の受け取りを足し、`InjectInput` の `viewId` を Game View に広げる。
4. `main.cpp` で、フレームの先頭に Game View の並びを `InputCollector` に渡す。
5. 「キーでのクリップの切り替え」（FR-PLAY-02）と「再生中のクリップの切り替え」（FR-ANIM-04）を続けて作り（D-PH-16）、`test_play_input.scene` を作る。
6. UI 自動化のテスト（下の 3）を通す。送れないとき（決めたこと 2）は、受け入れ条件 2 を L3 に移し、[99_人の確認](../99_人の確認.md) に足す。
7. `RunTests.bat` を Debug と Release で通す。`--count-allocations --play` で毎フレームのヒープ確保が 0 であることを確かめる。

### テストコード

```cpp
// 1. Tests/Runtime.Tests/Core/InputCollectorTests.cpp
TEST_CASE("input collector sums mouse motion and wheel steps over one frame")
{
    SDEngine::InputCollector collector;
    const SDEngine::InputEvent events[] = {MouseMove({10, 0}), MouseMove({5, -3}), Wheel(+1), Wheel(+1), KeyDown('2')};
    collector.Collect(events);
    const auto frame = collector.TakeFrame();
    CHECK(frame.mouse_delta == SDEngine::Int2{15, -3});
    CHECK(frame.wheel_steps == 2);
    CHECK(frame.pressed.Test('2'));
    CHECK(collector.TakeFrame().wheel_steps == 0);  // 取り出したら次のフレームは 0
}

TEST_CASE("focus follows the last focus event in the frame")
{
    // FocusGained → FocusLost の順で積むと has_focus は false、逆なら true
}

// 2. Tests/Runtime.Tests/Scene/PlayInputTests.cpp
TEST_CASE("play input is empty while stopped, paused, or without focus")  // 1
{
    using SDEngine::Scene::PlayState;
    for (const auto [state, focus] : {std::pair{PlayState::Stopped, true}, {PlayState::Paused, true}, {PlayState::Playing, false}})
    {
        PlayInputFixture fixture(state);
        fixture.Inject({FocusEvent(focus), KeyDown('2'), MouseMove({10, 10}), Wheel(+1)});
        fixture.RunPlayInputSystem();
        CHECK_FALSE(fixture.play_input.IsKeyDown('2'));
        CHECK(fixture.play_input.mouse_delta == SDEngine::Int2{0, 0});
        CHECK(fixture.play_input.wheel_steps == 0);
    }
}

TEST_CASE("play input holds the frame input while playing with focus")
{
    // Playing でフォーカスありのときだけ、'2' が押され、移動量とホイールが入る
}

TEST_CASE("frame step lets the input of that frame through")
{
    // Paused で RequestStep() したフレームだけ、入力が入る（FR-TIME-01 の FrameAdvance::is_step）
}
```

```csharp
// 3. Tests/Editor.UiTests/PlayInputTests.cs
[Fact]
public async Task PressingTwoInGameViewSwitchesCurrentClipToOne()  // 2
{
    using var app = EditorApp.Launch(testScene: "Tests/Scenes/test_play_input.scene");
    app.Toolbar.Play();
    app.GameView.Click();  // フォーカスを Game View の子ウィンドウに移す
    Keyboard.Type(VirtualKeyShort.KEY_2);
    var line = await app.Console.WaitForLine(l => l.Contains("Animator: Character clip -> 1"), TimeSpan.FromSeconds(10));
    Assert.NotNull(line);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 停止中、一時停止中、フォーカス無しで空 | `PlayInputTests`（L1）: 3 つの状態それぞれで入力を注入し、`PlayInputSystem` を 1 回動かして `PlayInput` が空であることを確かめる。再生中でフォーカスありのときだけ値が入ることも確かめる | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行、`Build/test-log.txt` |
| 2. 実際の 2 キーで Current Clip が 1 | `Tests/Editor.UiTests/PlayInputTests.cs`（L2）。2 キーを送ったあと、Console に替えた先の番号 1 のログの行が出るのを待つ。別プロセスの子ウィンドウにキーを送れないと分かったとき（[40_検証](../../仕様書/品質/40_検証.md) §3.6）は、この条件を L3 に移し、最後の人の確認で見る（決めたこと 2） | `Build/test-results.txt` の UI 自動化の行 |
| （補助）入力のまとめ方 | `InputCollectorTests`（L1） | `Build/test-results.txt` |
| （共通）ヒープ確保 | 毎フレームのヒープ確保 0（NFR-11。`Runtime.exe --count-allocations --play`、Release） | `Build/test-results.txt` |

### 先に要るもの

- 再生と停止（FR-TIME-02）、時間の一時停止とコマ送り（FR-TIME-01）
- Game View（FR-GV-01）、Scene View のカメラ操作（FR-SV-03。`Core/Input`、`InjectInput`）
- システムの自己登録と毎フレーム実行（FR-ECS-03）
- ログとシェーダエラーの Console 表示（FR-EDT-12）
- 受け入れ条件 2 は、キーでのクリップの切り替え（FR-PLAY-02）と再生中のクリップの切り替え（FR-ANIM-04）も要る

### 実装で確かめること

- Game View の子ウィンドウが、エディタの WPF のウィンドウからフォーカスを受け取れるか（`SetFocus` を別プロセスの子ウィンドウに呼べるか。`AttachThreadInput` が要るか）。要るときは理由をコメントに書く。
- キーを押したままフォーカスを失ったとき、`WM_KEYUP` が来ないので押されたままにならないか（`FocusLost` でキーの集合を空にする）。
- 右ドラッグ中のマウスのキャプチャ（`SetCapture`）を、Scene View（FR-SV-03）と同じ扱いにできるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. UI 自動化のテストは、Current Clip を、クリップを替えたときにランタイムが出す情報のログの 1 行（FR-ANIM-04）で読む。テストは Console（FR-EDT-12 の経路）でその行を待つ。通信のメッセージは足さない（D-EDT-16 と同じ）。
2. FlaUI で別プロセスの子ウィンドウにキーを送れるかは、Scene View を作るときに確かめた結果（[40_検証](../../仕様書/品質/40_検証.md) §3.6）に従う。送れなければ、受け入れ条件 2 を L3 に移し、最後の人の確認で見る。
- 並びの問題（D-PH-16）: 「再生中のキー入力」（FR-PLAY-01）と FR-PLAY-02 は互いに依存するので、続けて作り、受け入れ条件は 2 つがそろってから一緒に確かめる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: フォーカスの出入りは、別の印ではなく `InputEventType::FocusGained` / `FocusLost` として入力の並びに積み、`InputCollector` はフレームの中の最後の値を使う。フォーカスを失ったときは、押されているキーと右ボタンを空にする。理由: キーとフォーカスの前後が 1 つの並びの順で決まり、テストも同じ並びを注入するだけで済む。
4. 自己解決（D-PH-31）: `PlayInput` は `Scene` の中ではなくランタイム（`main.cpp`）が 1 つ持ち、`SystemContext::play_input` で渡す。理由: 全体送り（FR-EDT-14）で `Scene` を持ち替えても入力が消えず、ほかのランタイム全体の値を渡すときも `SystemContext` に足すだけで済む。
5. 自己解決（D-PH-31）: 受け入れ条件 2 と FR-PLAY-02、FR-ANIM-04 の統合テストは、テストシーン `Tests/Scenes/test_play_input.scene`（同梱のモデル、Animator の Clips[0] アイドル と Clips[1] 歩行、Clip Key Input、メインカメラ）で回す。画像テストではないので、40_検証 §3.8 の表には足さない。デモのシーン（FR-DEMO-01）の資材を待たずに作れる。理由: デモのシーンができる前に確かめられ、デモ v1 の (f) は同じテストをデモのシーンでも回すだけで済む。
6. 自己解決（D-PH-31）: FR-ANIM-04 のログの行の形は「`Animator: <エンティティの名前> clip -> <番号>`」（カテゴリ `Animation`、種類は情報）にする。UI 自動化のテストはこの文字列を探す。理由: 行の形を 1 か所に決めておけば、テストとデモ（FR-DEMO-01）の UI 自動化で同じ待ち方を使い回せる。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

7. `--count-allocations --play` の `--play`（起動したら再生の状態にする）は、表でいちばん前にそれを使う「Animator コンポーネントとボーン更新」（FR-ANIM-02。07）で最小の形を作ったものを使う。この要件では足さない（デモ v1（FR-DEMO-01）は、`--frames` を省いたときのフレーム数だけを足す）。理由: ヒープ確保の確認（NFR-11）に要る引数が、表で前の要件でそろう（D-PH-17）。
8. 受け入れ条件 2 のテストシーン（`test_play_input.scene`）のキャラクターのエンティティの名前は `Character` にする（デモのシーンも同じ。FR-DEMO-01 の決めたこと 9）。UI 自動化は「`Animator: Character clip -> 1`」を待つ。理由: テストとデモで待つ文字列を 1 つにできる。

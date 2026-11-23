# FR-SV-03 Scene View のカメラ操作

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、S-05 の操作の表、3.4 節の「カメラ速度の変え方」）、D-CNV-01（左手系・Y-up・メートル）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（Scene View のカメラはランタイムが持ち、`ViewCamera` でエディタが記録する。`FocusSelection`）、D-EDT-16（`InjectInput` と `--test-mode`、`QueryViewCamera`、`SetViewOptions.cameraSpeed`）、D-EDT-17 の (3)（F はショートカットとして返す）、D-EDT-21（`SetViewCamera`）、D-EDT-31（`SetViewCamera` の距離、`ViewCamera` と `QueryViewCameraResult` の項目）、D-ENG-52、D-TST-09、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5 から作った。子ウィンドウは FR-SV-01、描画データとメッシュの境界は FR-ECS-04 と内蔵プリミティブ（FR-PLC-03）のもの（どれも表で前にある）。

入力の型（`Core/Input`）と、テストだけの命令 `InjectInput` は、表の順で最初に使うこの要件で作る（D-PH-17。ギズモ FR-SV-05 が使い、ショートカット FR-EDT-07 が広げる）。受け入れ条件 3 の「F でランタイムがショートカットを返す」も、FR-SV-01 の Ctrl+Z の最小の転送に F を足す形で、この要件で作って確かめる（D-PH-17。11 個のキーの分類 `ShortcutFilter` は FR-EDT-07 で作る）。

エディタからランタイムへの命令 `SetViewCamera{viewId, position, rotation, speed, distance}`（位置、向き、速度と、注視点までの距離。距離で回転の中心を戻す。D-EDT-21、D-EDT-31）も、`ViewCamera` とその記録（`ViewCameraState`）を作るこの要件で作る。`SetViewOptions` は、この要件で 1 つの持ち主 `SceneViewOptions` を作り、いつも今の値をすべて載せて送る（下の「決めたこと（2026-11-23）」）。「ランタイム停止時の継続と再起動」（FR-EDT-15）の「起動し直した後の画像が一致」は、これでカメラを戻して満たす。カメラを持つのはランタイムのまま（21 3.4 節の表）。

### 受け入れ条件（仕様書のまま）

1. 統合テスト: ヘッドレスのランタイムに入力メッセージ（`InjectInput`。右ドラッグ、Alt+左ドラッグ、中ボタン、ホイール、WASD / Q / E、F）を送り、`QueryViewCamera{viewId}` で返るカメラの位置と向きが、CPU で計算した期待値と 1e-4 以内。
2. カメラ速度を `SetViewOptions.cameraSpeed` で変えると、移動量が速度に比例する。
3. F で、ランタイムがショートカットを返し、それを受けて `FocusSelection` を送ると、注視点が選択物の AABB の中心になる。
4. UI 自動化: Scene View の子ウィンドウへ実際のマウス入力を送り、カメラが期待する向きに動く（符号）。別プロセスの子ウィンドウへ送れなければ、統合テストだけで判定し、送れなかった事実を記録して、実機の操作は最後の人の確認（L3）で見る。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Input.h/.cpp` | `SDEngine::InputEvent`、`InputQueue` | キー、マウスのボタン、移動、ホイールの入力。ウィンドウスレッド（FR-SV-01）で積み、メインスレッドがフレームの先頭で取り出す。並びは使い回し、定常状態でヒープを確保しない（D-ENG-37） |
| EditorLink | `Runtime/EditorLink/ViewHost.cpp`（変える） | 子ウィンドウの入力 | 子ウィンドウの Win32 の入力を `InputQueue` に積む。右ドラッグ中はマウスをキャプチャする。FR-SV-01 の Ctrl+Z の転送を `InputQueue` から取り出した入力で行うように直し、右ドラッグ中でない F も `Shortcut{chord: "F"}` として返す（カメラには渡さない。最小の形。D-PH-17） |
| EditorLink | `Runtime/EditorLink/InputInjector.h/.cpp` | `InputInjector` | `InjectInput{viewId, events}` を、Win32 の入力と同じ `InputQueue` に入れる。`--test-mode` で起動したときだけ受け付け、そうでなければ拒否してログに書く（D-EDT-16）。`--test-mode` の引数が無ければここで足す |
| EditorLink | `Runtime/EditorLink/SceneCameraController.h/.cpp` | `SDEngine::EditorLink::SceneCameraController` | 注視点、向き（ヨーとピッチ）、距離、速度を持つ。`HandleInput(const InputEvent&)` と `Update(delta_seconds)`。右ドラッグ中は WASD で前後左右、Q / E で下 / 上、マウスで見回す。Alt＋左ドラッグで注視点を中心に回る。中ボタンでパン。ホイールでズーム。右ドラッグ中のホイールで速度を変える（3.4 節）。式と定数は `SceneCameraSettings` の 1 か所に置く（値は「確認したいこと（利用者に聞く）」の 1） |
| EditorLink | `Runtime/EditorLink/SceneCameraController.cpp` | `FocusOn(const Aabb&)` | `FocusSelection` を受けたら、選択物の AABB の中心を注視点にする |
| EditorLink | `Runtime/EditorLink/SelectionBounds.h/.cpp` | `ComputeSelectionBounds(world, selection)` | 選択物の AABB。メッシュを持つエンティティは、メッシュのローカルの境界をワールドの Transform で変換した箱（FR-ECS-04 の描画データ、FR-PLC-03 のプリミティブ）。メッシュを持たないものは、位置を中心にした 1 m の立方体。複数選択は全員の箱を合わせた箱。ギズモの Center（FR-SV-05）も使う |
| EditorLink | `Runtime/EditorLink/ViewHost.cpp`（変える） | `ViewCamera`、`QueryViewCamera`、`SetViewCamera` | `SetViewCamera{viewId, position, rotation, speed, distance}` を受けたら、そのビューのカメラをその値にし、注視点までの距離から回転の中心を戻す（D-EDT-21、D-EDT-31）。カメラが動いているあいだ `ViewCamera{viewId, pivot, rotation, distance, speed}`（注視点、向き、距離、速度。D-EDT-31）を 10 Hz まで送り、止まったら最後の値を送る（C §3 の一覧の間引き）。`QueryViewCamera{viewId}` に `QueryViewCameraResult{viewId, position, rotation, speed, pivot, distance, yaw, pitch}`（位置、向き、速度、注視点、距離、yaw、pitch。角度は度。D-EDT-16、D-EDT-31）を返す。`SetViewOptions.cameraSpeed` で速度を置く。描画のビューと射影の行列をカメラから作る |
| Core | `Core/Math.h`（02 の FR-RHI-06 で作ったもの。足す） | `SDEngine::Float3`、`Matrix4x4`、`Aabb` | 02 の FR-RHI-06 の数学の型を使う。足りない関数（ヨーとピッチからの回転、ビューと射影の行列、`Aabb` とその変換と合併）を足す。回転の値は ValueTypes.h の `Quaternion`（FR-ECS-05）を受け、`Core/Math.h` に 2 つ目の `Quaternion` は作らない。ワールド行列は FR-ECS-02 の `LocalToWorld`（`XMFLOAT4X4`）から移す |
| Editor.Core | `Shortcuts/ShortcutDispatcher.cs`（FR-SV-01 で作ったものに足す） | `ShortcutDispatcher` | `F` を受けたら、今の選択（FR-INS-01 の `SelectionService`）があれば `FocusSelection{viewId}` を送る（D-EDT-17 の (3)）。FR-EDT-07 で `FocusSelectionCommand` と `ShortcutMap` にまとめる |
| Editor.Core | `SceneView/SceneViewOptions.cs` | `SDEngine.Editor.Core.SceneView.SceneViewOptions` | 1 つのビューの表示の設定の持ち主。`SetViewOptions` を送るのはこのクラスだけ。どの値が変わっても、つないだときも、今の値をすべて載せた `SetViewOptions` を FR-EDT-05 の `IRuntimeChannel` で送る（最新が勝つ制御のコマンド。止まっているあいだは送らない）。この要件では `viewId` と `cameraSpeed` を持ち、Gizmos の表示（FR-SV-06）、スナップの刻み（FR-PLC-04）、描画モード（FR-SV-08）は、それぞれの要件がここと本文に足す。値はエディタを閉じると忘れる |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | `SetViewOptions`（cmd、`seq` 無し） | 本文は `{viewId, cameraSpeed}`。後の要件が構造体（`gizmos`、`snap`）を足す（FR-EDT-03 で型情報に足した `struct`）。受けた側は本文の値で、そのビューの設定を丸ごと置き換える |
| Editor.Core | `SceneView/SceneViewToolbarViewModel.cs` | `SDEngine.Editor.Core.SceneView.SceneViewToolbarViewModel` | カメラ設定の速度の数値欄（3.4 節）。変えたら `SceneViewOptions.CameraSpeed` を変える（送るのは `SceneViewOptions`）。`ViewCamera` の `speed` を受けて表示を直す |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | `SetViewCamera`（cmd） | 本文は `{viewId, position, rotation, speed, distance}`（D-EDT-21、D-EDT-31）。登録したら `Tools/sd.ps1 protocol` で生成物を書き直す（FR-EDT-02。D-EDT-20） |
| Editor.Core | `SceneView/ViewCameraState.cs` | `SDEngine.Editor.Core.SceneView.ViewCameraState` | `ViewCamera` イベントで届いたカメラ（`viewId` ごとの注視点、向き、距離、速度。D-EDT-31）を、ビューごとに記録する。接続が切れても値を持つ。`LastCamera(viewId)` は、一度も受け取っていなければ null。停止中のメニューからの作成（FR-PLC-01）の注視点と、`SetViewCamera` の送り直しが使う（カメラの記録はこの 1 つだけ） |
| Editor.Core | `SceneView/SceneViewViewModel.cs`（変える） | — | `ViewAttach` のあと、`ViewCameraState.LastCamera(viewId)` があれば `SetViewCamera` で送り直し、知らなければ送らない（D-EDT-21）。UI 自動化のため、`StatusText` にヨーとピッチも足す（`yaw=12.5;pitch=-3.0` の形。FR-SV-01 の `ItemStatus` と同じ道筋） |
| Editor | `SceneView/SceneViewToolbar.xaml` | カメラ設定 | Scene View のツールバーに、速度の数値欄を出すカメラ設定を置く |

- カメラの毎フレームの処理（`Update`、行列の計算）は、定常状態でヒープを確保しない（D-ENG-37）。
- 角度はデータと表示では度、内部の計算ではラジアン（02_規約 §3.1）。
- F キーは、この要件の最小の転送で `Shortcut` として返し、エディタの `ShortcutDispatcher` が `FocusSelection` を送る。受け入れ条件 3 はこの道筋で、この要件の番で確かめる。11 個のキーの分類（`ShortcutFilter`）への載せ替えは FR-EDT-07。

### 手順

1. `Core/Input` と `InputInjector` を作り、子ウィンドウの入力を `InputQueue` に積む。C++ の単体テスト（下の 1）。
2. `SceneCameraController` の C++ の単体テスト（下の 2〜4）を先に書く。期待値は、テストの中に別に書いた CPU の参照の式で出す（同じ関数を呼ばない）。
3. `SceneCameraController` と `ComputeSelectionBounds` を作り、`ViewHost` につないで描画の行列に使う（下の 5）。
4. `ViewCamera` と `QueryViewCamera` と `SetViewOptions.cameraSpeed`、`SetViewCamera`（D-EDT-21、D-EDT-31）、エディタの `SceneViewOptions` と `ViewCameraState` と `ViewAttach` のあとの送り直し、ツールバーの速度の数値欄を作る（下の 6）。
5. 統合テスト（下の 7）。Runtime.exe を `--test-mode` で起動し、入力は `InjectInput`、カメラは `QueryViewCamera` で読む。
6. UI 自動化（下の 8）。子ウィンドウにマウス入力を送れたかを記録する。
7. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```cpp
// 1. Tests/Runtime.Tests/EditorLink/InputInjectorTests.cpp
TEST_CASE("InjectInput is queued only in test mode")
{
    SDEngine::InputQueue queue;
    SDEngine::EditorLink::InputInjector({.test_mode = false}, queue).Apply(TestMessages::InjectKey('W'));
    CHECK(queue.Drain().empty());
    SDEngine::EditorLink::InputInjector({.test_mode = true}, queue).Apply(TestMessages::InjectKey('W'));
    CHECK(queue.Drain().size() == 1);
}

// Tests/Runtime.Tests/EditorLink/SceneCameraControllerTests.cpp
TEST_CASE("Alt + left drag orbits around the pivot")  // 2
{
    SceneCameraController camera(TestCameras::LookingAtOriginFrom({0, 0, -10}));
    camera.HandleInput(KeyDown(VK_MENU));
    camera.HandleInput(MouseDown(MouseButton::Left, {100, 100}));
    camera.HandleInput(MouseMove({140, 100}));
    const CameraPose expected = Reference::Orbit(TestCameras::LookingAtOriginFrom({0, 0, -10}), {40, 0});
    CHECK(Distance(camera.GetPosition(), expected.position) <= 1e-4f);
    CHECK(AngleBetween(camera.GetForward(), expected.forward) <= 1e-4f);
}

TEST_CASE("movement during a right drag is proportional to the camera speed")  // 3
{
    const float moved_1 = MoveForwardFor(1.0f, /*speed*/ 1.0f);
    const float moved_2 = MoveForwardFor(1.0f, /*speed*/ 2.0f);
    CHECK(std::abs(moved_2 - 2.0f * moved_1) <= 1e-4f);
}

TEST_CASE("F moves the pivot to the center of the selection AABB")  // 4
{
    SceneCameraController camera(TestCameras::Default());
    camera.FocusOn({.min = {1, 2, 3}, .max = {3, 4, 5}});
    CHECK(Distance(camera.GetPivot(), {2, 3, 4}) <= 1e-4f);
}

// Tests/Runtime.Tests/EditorLink/SelectionBoundsTests.cpp
TEST_CASE("selection bounds use mesh bounds, a 1 m cube without a mesh, and merge several")  // 5
{
    // Cube（FR-PLC-03。半辺 0.5）を (2, 0, 0) に、メッシュの無いエンティティを (-2, 0, 0) に置く
    // → 1 つ目だけ: min (1.5, -0.5, -0.5) max (2.5, 0.5, 0.5)。2 つ目だけ: 1 m の立方体。両方: 合わせた箱
}
```

```csharp
// 6. Tests/Editor.Tests/SceneView/SceneViewToolbarViewModelTests.cs
[Fact]
public void SpeedChangedInTheRuntimeIsShownInTheToolbar() { /* speed を載せた ViewCamera を受ける → 数値欄の値が変わる */ }

[Fact]
public void TypingASpeedSendsCameraSpeed() { /* 数値欄に 3 → FakeRuntimeChannel の LastSent<SetViewOptions>() の cameraSpeed が 3（SceneViewOptions が送る） */ }

[Fact]
public void ViewOptionsAreSentWholeAgainAfterReconnecting() { /* 止まっているあいだに速度を変える → 送らない → RaiseConnected → 今の値の SetViewOptions を 1 回 */ }

// Tests/Editor.Tests/SceneView/SceneViewViewModelTests.cs（D-EDT-21）
[Fact]
public void AfterViewAttach_TheLastKnownCameraIsSentWithSetViewCamera() { /* ViewCamera を受けて記録 → ViewAttach → SetViewCamera の位置、向き、速度、距離が記録した値（D-EDT-31） */ }

[Fact]
public void AfterViewAttach_NothingIsSentWhenNoCameraIsKnown() { /* ViewCamera を受けていない → ViewAttach → SetViewCamera は送らない */ }

// 7. Tests/Editor.UiTests/SceneView/SceneCameraIntegrationTests.cs（受け入れ条件 1〜3。--test-mode。GPU を使わない）
//    InjectInput で右ドラッグ、Alt+左ドラッグ、中ボタン、ホイール、WASD / Q / E の台本を送り、
//    QueryViewCamera の位置と向きが、テストの中の CPU の式の値と 1e-4 以内。
//    cameraSpeed を 1 と 2 にして同じ W の入力 → 移動量が 2 倍（1e-4 以内）。
//    SetSelection をテストから送って 1 つのエンティティを選び（エディタからの選択の送信 SelectionSync は FR-EDT-10）、
//    InjectInput で F を送る → ランタイムが Shortcut{F} を返し、それを受けて FocusSelection を送る
//    → 注視点が AABB の中心（1e-4 以内）。
//    SetViewCamera{viewId, position, rotation, speed, distance} を送る → QueryViewCameraResult の位置、向き、速度、距離が送った値と 1e-4 以内（D-EDT-21、D-EDT-31）。
// 8. Tests/Editor.UiTests/SceneView/SceneCameraUiTests.cs（受け入れ条件 4）: 子ウィンドウの上で右ボタンを押したまま右へ動かす
//    → 入れ物の ItemStatus のヨーが増える（符号だけを見る）。
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 入力ごとの位置と向きが 1e-4 以内 | `SceneCameraControllerTests` と `SceneCameraIntegrationTests`（`InjectInput`、`QueryViewCamera`） | `Build/test-results.txt`、`Build/test-log.txt` |
| 2. 移動量が速度に比例 | 同上（`SetViewOptions.cameraSpeed`） | 同上 |
| 3. F で AABB の中心 | `SelectionBoundsTests`、同上（`InjectInput` の F → `Shortcut` → `FocusSelection`。この要件の最小の転送） | 同上 |
| （D-EDT-21）`SetViewCamera` でカメラが戻る | `SceneViewViewModelTests` と `SceneCameraIntegrationTests` の `SetViewCamera` の場合。FR-EDT-15 の再起動の画像テストが使う | 同上 |
| 4. 実際のマウスで向き（符号） | `SceneCameraUiTests`。送れなければ記録して、統合テストだけで判定し、実機は最後の人の確認（L3） | 同上、記録 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- FlaUI のマウス入力（`SendInput`）が、別プロセスの子ウィンドウに届くか（[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5）。
- 右ドラッグ中にマウスが子ウィンドウの外へ出ても操作が続くよう、ランタイムがマウスをキャプチャできるか。
- `SetViewCamera` の位置を、`ViewCamera` の中身（注視点、向き、距離）から求めて足りるか。注視点と距離は、`SetViewCamera` の `distance` で戻す（D-EDT-31）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. F の AABB は、メッシュを持つエンティティはメッシュの境界（FR-ECS-04 と FR-PLC-03 が表で前に移ったので、この要件で使う）、メッシュを持たないものは位置を中心にした 1 m の立方体、複数選択は全員の箱を合わせた箱。
2. カメラ速度は、エディタから `SetViewOptions.cameraSpeed` で送り（D-EDT-16）、右ドラッグ中のホイールでランタイムが変えた値は `ViewCamera` の `speed` でエディタに返す。
3. 統合テストのカメラは、問い合わせ `QueryViewCamera{viewId}`（応答は位置、向き、速度、注視点、距離、yaw、pitch。角度は度。D-EDT-31）で読む（D-EDT-16 に従う。おすすめの「最後の `ViewCamera` で比べる」案は使わない）。UI 自動化からは、FR-SV-01 と同じく入れ物の `ItemStatus` で読む。
4. 受け入れ条件 3 の「F でランタイムがショートカットを返す」は、FR-SV-01 の Ctrl+Z の最小の転送に F を足して、この要件で確かめる（D-PH-17）。FR-EDT-07 が `ShortcutFilter` と `ShortcutMap` に載せ替えて広げる。
5. `SetViewCamera`（D-EDT-21）は、表で FR-EDT-15 より前にあり、`ViewCamera` とその記録（2026-11-23 に `ViewCameraState` の 1 つにした）を作るこの要件で作る。
6. カメラ操作の式と定数（1 画素あたりの回転の角度、パンの量、ホイール 1 目盛りのズームの倍率、既定の速度、ホイールでの速度の変え方と範囲）は、Unity の操作感に近い暫定値で進める。暫定値は `SceneCameraSettings` の 1 か所に置き、テストの期待値は同じ定数から CPU の式で出す。測った値と使い心地を記録し、最後の人の確認（[99](../99_人の確認.md)）で決める（D-PH-23。2026-11-22、利用者の決定）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. `SetViewOptions` は、いつも今の値をすべて載せて送る（部分送りにしない）。送るのは `SceneViewOptions` だけで、ツールバー（FR-SV-06）とスナップ（FR-PLC-04）と描画モード（FR-SV-08）は、その値を変えるだけにする。ランタイムは受けた本文でビューの設定を丸ごと置き換える。
2. カメラの記録は `SceneView/ViewCameraState` の 1 つにする（以前の `LastCamera`）。作成物の注視点への配置（FR-PLC-01）は、これを使い、別の記録を作らない。
3. 行列の型は 02 の FR-RHI-06 の `Matrix4x4`（以前の `Float4x4` を直した）。回転は ValueTypes.h の `Quaternion`。

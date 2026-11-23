# FR-SV-05 移動・回転・拡大ギズモ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2）、D-ENG-08（ImGui と ImGuizmo はエンジン側のビューポートの中だけ）、D-ENG-52（ImGui と ImGuizmo の `.cpp` は RenderPipeline でビルドする。ギズモの操作は `Runtime/EditorLink/`）、D-EDT-10、D-EDT-16（`QueryGizmo{viewId}`、`InjectInput`）、Q-EDT-14（ドラッグ中はランタイムが先に動かして見せ、エディタが 1 回の Undo にする）、Q-VP-06（ドラッグ中はエンジン側でマウスをキャプチャ）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（`GizmoBegin` / `GizmoUpdate`（絶対値）/ `GizmoEnd` / `GizmoCancel`、エコーバック、切断での取りやめ）、[libraries](../../rules/libraries.md) から作った。ツールの状態は FR-EDT-05 の `ToolState`、Undo は FR-EDT-08 の `UndoTransaction`、カメラと入力と選択物の箱は FR-SV-03 のもの（どれも表で前にある）。グリッドスナップ（FR-PLC-04）は別の要件。

### 受け入れ条件（仕様書のまま）

1. 統合テスト: ドラッグの開始・更新・終了のメッセージを送り、Transform が軸方向に、CPU の式との差 1e-5 以内（回転は 0.02 rad 以内。D-EDT-34）で動き、Undo が 1 回分だけ積まれる。Local / Global、Pivot / Center も同じ。
2. UI 自動化（別プロセスの子ウィンドウへ入力を送れるとき）: ランタイムに `QueryGizmo{viewId}` で問い合わせたギズモ軸の画面位置からドラッグし、ほかの軸の変化が 1e-3 以下。送れなければ統合テストだけで判定する（「Scene View のカメラ操作」と同じ扱い）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| 設定 | `RenderPipeline.vcxproj`、`libraries.md`（変える） | Dear ImGui（Win32 と DX12 のバックエンドを含む）、ImGuizmo の `.cpp` | RenderPipeline でビルドする（D-ENG-52）。ビューポート内の表示（FR-SV-02。表で前）で ImGui を足していれば、ImGuizmo だけを足す。[libraries](../../rules/libraries.md) の「ビルド」の欄を書き換える |
| EditorLink | `Runtime/EditorLink/GizmoController.h/.cpp` | `SDEngine::EditorLink::GizmoController` | 毎フレーム、選択（`SetSelection`）と `SetTool`（Move / Rotate / Scale、Local / Global、Pivot / Center）で `ImGuizmo::Manipulate` を呼ぶ。Center は選択物の箱（FR-SV-03 の `ComputeSelectionBounds`）の中心。選択のうち、ほかの選択の子孫になっているものは動かさない。ドラッグが始まったらマウスをキャプチャし（Q-VP-06）、`GizmoBegin{session, tool, space, entities}` を送る。ドラッグ中は自分のワールドの Transform を先に動かし、`GizmoUpdate`（ローカル Transform の絶対値）を 1 フレームに 1 回まで送る。離したら `GizmoEnd`、取りやめは `GizmoCancel` |
| EditorLink | `Runtime/EditorLink/GizmoController.cpp` | `QueryGizmo` の応答 | `QueryGizmo{viewId}` に、ギズモの中心と各軸の先の画面の座標（物理ピクセル）を返す（D-EDT-16） |
| EditorLink | `Runtime/EditorLink/ViewHost.cpp`（変える） | — | ImGui のフレームを始め、ギズモを描く（パス 17「ImGui（ビューポート内）」。D-RND-01）。ギズモの上の左クリックはピック（FR-SV-04）に渡さない |
| Editor.Core | `SceneView/GizmoSession.cs` | `SDEngine.Editor.Core.SceneView.GizmoSession` | `GizmoBegin` で `UndoTransaction` を開き、開始の値を持つ。今開いている `session` の `GizmoUpdate` だけを受けてエディタのデータに反映し、ランタイムへは送り返さない。`GizmoEnd` で Undo を 1 項目積み、`SetFields` で確定の値を送る（エコーバック）。切断したら開始の値に戻し、Undo を積まない。`GizmoCancel` も切断と同じく開始の値に戻して Undo を積まず、開始の値を `SetFields` でランタイムへ送る（ランタイムの先の動きを戻すため） |

- ギズモの毎フレームの処理（ビューポートの ImGui）は、定常状態でヒープを確保しない（D-ENG-37）。ImGui に渡す文字列は準備のときに作ったものを使う（D-ENG-42）。
- ドラッグ中は digest の確認を送らない（21 3.4 節。止めるのは FR-EDT-14 の側）。
- 切断と再起動の全体の扱い（FR-EDT-15）は表で後にあるが、`GizmoSession` の取りやめは切断の知らせ（FR-EDT-13）だけで作れる。

### 手順

1. `GizmoSession` の C# のテスト（下の 1〜4）を先に書き、作る。
2. ImGuizmo（と、まだ無ければ ImGui）の `.cpp` を RenderPipeline のビルドに足す。`Tests/Runtime.Tests/ExternalLibraries.cpp` に 1 つ足す。
3. `GizmoController` の C++ のテスト（下の 5、6）を先に書く。ImGui の文脈を描画なしで作り、マウスの位置を与えて `Manipulate` を動かす。期待値は、マウスの光線と軸（移動）、平面（回転）の CPU の式で出す。
4. `GizmoController` と `QueryGizmo` を作り、`ViewHost` につなぐ。
5. 統合テスト（下の 7）。Runtime.exe を `--test-mode` で起動し、軸の位置を `QueryGizmo` で問い合わせ、`InjectInput` でドラッグする。
6. UI 自動化（下の 8）。子ウィンドウに入力を送れたかを記録する。
7. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```csharp
// Tests/Editor.Tests/SceneView/GizmoSessionTests.cs
[Fact]
public void BeginUpdatesAndEndMakeOneUndoEntryAndOneEcho()  // 1
{
    var (document, cube) = TestScenes.OneEntity();
    var stack = new UndoStack();
    var channel = new FakeRuntimeChannel(connected: true);
    var session = new GizmoSession(document, stack, channel);
    session.OnBegin(new GizmoBegin { Session = 1, Entities = [cube] });
    for (var i = 1; i <= 5; ++i) { session.OnUpdate(TestMessages.GizmoUpdate(1, cube, position: Vec3(i, 0, 0))); }
    Assert.Empty(channel.Sent<SetFields>());                        // ドラッグ中は送り返さない
    session.OnEnd(TestMessages.GizmoEnd(1, cube, position: Vec3(5, 0, 0)));
    Assert.Equal(1, stack.UndoCount);
    Assert.Single(channel.Sent<SetFields>());                        // 終わりのエコーバック
    stack.Undo();
    Assert.Equal(Vec3(0, 0, 0), document.Transform(cube).Position);
}

[Fact]
public void UpdateOfAnotherSessionIsIgnored() { /* session = 2 の Update は値を変えない */ }  // 2

[Fact]
public void DisconnectDuringDragRestoresBeginValuesAndAddsNoUndo() { /* Begin → Update → 切断 → 値は開始のまま、UndoCount = 0 */ }  // 3

[Fact]
public void CancelRestoresBeginValuesAddsNoUndoAndSendsThemBack()  // 4
{
    // Begin → Update(3, 0, 0) → Cancel → 値は開始のまま、UndoCount = 0、SetFields の localPosition が開始の値
}
```

```cpp
// 5. Tests/Runtime.Tests/EditorLink/GizmoControllerTests.cpp
TEST_CASE("dragging the X axis of the move gizmo moves along X by the ray-axis formula")
{
    SDEngine::EditorLink::GizmoController gizmo(TestCameras::LookingAtOriginFrom({0, 2, -10}), 640, 360);
    gizmo.SetTool({.tool = Tool::Move, .space = Space::Global, .pivot = Pivot::Pivot});
    gizmo.SetSelection({TestTransforms::AtOrigin()});
    const Float2 start = gizmo.GetAxisScreenPosition(Axis::X);
    gizmo.Drag(start, start + Float2{60, 0});
    const Float3 expected = Reference::ClosestPointOnAxis(TestCameras::RayThrough(start + Float2{60, 0}), {1, 0, 0})
                          - Reference::ClosestPointOnAxis(TestCameras::RayThrough(start), {1, 0, 0});
    CHECK(Distance(gizmo.GetSelection()[0].position, expected) <= 1e-5f);
}
// Local / Global と Pivot / Center（中心は選択物の箱の中心）も、同じ形の TEST_CASE を書く

// 6. 同じファイル
TEST_CASE("a selected child of another selected entity is not moved twice")
{
    // 親 P と子 C を両方選び、X に 1 動かす → P のローカルは +1、C のローカルは変わらない（ワールドで +1 だけ動く）
}
```

```csharp
// 7. Tests/Editor.UiTests/SceneView/GizmoIntegrationTests.cs（受け入れ条件 1。--test-mode）
//    QueryGizmo で軸の画面位置を問い合わせ、InjectInput でそこからドラッグ → GizmoBegin / Update / End が届き、
//    Editor.Core の GizmoSession に通すと、Transform が CPU の式と 1e-5 以内、UndoCount = 1。Local / Global、Pivot / Center の 4 通り。
// 8. Tests/Editor.UiTests/SceneView/GizmoUiTests.cs（受け入れ条件 2）: QueryGizmo の X 軸の位置から実際のマウスでドラッグ
//    → Y と Z の変化が 1e-3 以下。
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 軸方向に 1e-5、Undo 1 回、Local / Global、Pivot / Center | `GizmoControllerTests`、`GizmoSessionTests`、`GizmoIntegrationTests` | `Build/test-results.txt`、`Build/test-log.txt` |
| 2. 実際のドラッグでほかの軸の変化が 1e-3 以下 | `GizmoUiTests`（`QueryGizmo`）。送れなければ記録して、統合テストだけで判定する | 同上、記録 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- Scene View にギズモが出て、ドラッグで動くことは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- ImGuizmo（master の 105e4fd）を、描画なしの ImGui の文脈で `Manipulate` だけ動かせるか（C++ の単体テストのため）。
- ImGuizmo の行列の向き（列優先）と、`Core/Math.h` の行列（FR-ECS-02）の向きの変換。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. ImGui（Win32 と DX12 のバックエンドを含む）と ImGuizmo の `.cpp` は RenderPipeline でビルドする（D-ENG-52 の (3)）。
2. ギズモ軸の画面位置は、問い合わせ `QueryGizmo{viewId}` で取る（D-EDT-16）。応答は中心と各軸の先の画面の座標（物理ピクセル）。
3. Center は、選択したもの全員の AABB を合わせた箱の中心（AABB は FR-SV-03 の決めたことと同じ）。
4. `GizmoCancel` を受けたら、切断と同じく開始の値に戻し、Undo を積まず、開始の値を `SetFields` でランタイムへ送る。
5. 親と子を両方選んで動かしたときは、Unity と同じく、ほかの選択の子孫になっているものは動かさない。

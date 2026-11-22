# FR-SV-05 移動・回転・拡大ギズモ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2）、D-ENG-08（ImGui と ImGuizmo はエンジン側のビューポートの中だけ）、D-EDT-10、Q-EDT-14（ドラッグ中はランタイムが先に動かして見せ、エディタが 1 回の Undo にする）、Q-VP-06（ドラッグ中はエンジン側でマウスをキャプチャ）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（`GizmoBegin` / `GizmoUpdate`（絶対値）/ `GizmoEnd` / `GizmoCancel`、エコーバック、切断での取りやめ）、[libraries](../../rules/libraries.md)（ImGui と ImGuizmo の `.cpp` のビルドは未設定）から作った。ツールの状態は FR-EDT-05 の `ToolState`、Undo は FR-EDT-08 の `UndoTransaction`、カメラは FR-SV-03 のもの。グリッドスナップ（FR-PLC-04）は別の要件。

### 受け入れ条件（仕様書のまま）

1. 統合テスト: ドラッグの開始・更新・終了のメッセージを送り、Transform が軸方向に、CPU の式との差 1e-5 以内で動き、Undo が 1 回分だけ積まれる。Local / Global、Pivot / Center も同じ。
2. UI 自動化（別プロセスの子ウィンドウへ入力を送れるとき）: ランタイムに問い合わせたギズモ軸の画面位置からドラッグし、ほかの軸の変化が 1e-3 以下。送れなければ統合テストだけで判定する（「Scene View のカメラ操作」と同じ扱い）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| 設定 | `.vcxproj`、`libraries.md`（変える） | Dear ImGui、ImGuizmo の `.cpp` | ビルドするプロジェクトを決めて足し、[libraries](../../rules/libraries.md) の「ビルド」の欄を書き換える（どのプロジェクトかは「確認したいこと」の 1） |
| Runtime.exe | `EditorView/GizmoController.h/.cpp`（置き場所は FR-EDT-07 の「確認したいこと」の 5） | `GizmoController` | 毎フレーム、選択（`SetSelection`）と `SetTool`（Move / Rotate / Scale、Local / Global、Pivot / Center）で `ImGuizmo::Manipulate` を呼ぶ。ドラッグが始まったらマウスをキャプチャし（Q-VP-06）、`GizmoBegin{session, tool, space, entities}` を送る。ドラッグ中は自分のワールドの Transform を先に動かし、`GizmoUpdate`（ローカル Transform の絶対値）を 1 フレームに 1 回まで送る。離したら `GizmoEnd`、取りやめは `GizmoCancel` |
| Runtime.exe | `EditorView/ViewHost.cpp`（変える） | — | ImGui のフレームを始め、ギズモを描く（パス 17「ImGui（ビューポート内）」。D-RND-01） |
| Editor.Core | `SceneView/GizmoSession.cs` | `SDEngine.Editor.Core.SceneView.GizmoSession` | `GizmoBegin` で `UndoTransaction` を開き、開始の値を持つ。今開いている `session` の `GizmoUpdate` だけを受けてエディタのデータに反映し、ランタイムへは送り返さない。`GizmoEnd` で Undo を 1 項目積み、`SetFields` で確定の値を送る（エコーバック）。切断したら開始の値に戻し、Undo を積まない（FR-EDT-15）。`GizmoCancel` は「確認したいこと」の 4 |

- ギズモの毎フレームの処理（ビューポートの ImGui）は、定常状態でヒープを確保しない（D-ENG-37）。ImGui に渡す文字列は準備のときに作ったものを使う（D-ENG-42）。
- ドラッグ中は digest の確認を送らない（21 3.4 節。止めるのは FR-EDT-14 の側）。

### 手順

1. `GizmoSession` の C# のテスト（下の 1〜3）を先に書き、作る。
2. ImGui と ImGuizmo の `.cpp` をビルドに足す（「確認したいこと」の 1）。`Tests/Runtime.Tests/ExternalLibraries.cpp` に 1 つ足す。
3. `GizmoController` の C++ のテスト（下の 4）を先に書く。ImGui の文脈を描画なしで作り、マウスの位置を与えて `Manipulate` を動かす。期待値は、マウスの光線と軸（移動）、平面（回転）の CPU の式で出す。
4. `GizmoController` を作り、`ViewHost` につなぐ。
5. 統合テスト（下の 5）。入力の送り方は FR-EDT-07 の「確認したいこと」の 3、軸の画面位置の問い合わせは「確認したいこと」の 2。
6. UI 自動化（下の 6）。子ウィンドウに入力を送れたかを記録する。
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
```

```cpp
// 4. Tests/Runtime.Tests/EditorView/GizmoControllerTests.cpp
TEST_CASE("dragging the X axis of the move gizmo moves along X by the ray-axis formula")
{
    GizmoController gizmo(TestCameras::LookingAtOriginFrom({0, 2, -10}), 640, 360);
    gizmo.SetTool({.tool = Tool::Move, .space = Space::Global, .pivot = Pivot::Pivot});
    gizmo.SetSelection({TestTransforms::AtOrigin()});
    const Float2 start = gizmo.GetAxisScreenPosition(Axis::X);
    gizmo.Drag(start, start + Float2{60, 0});
    const Float3 expected = Reference::ClosestPointOnAxis(TestCameras::RayThrough(start + Float2{60, 0}), {1, 0, 0})
                          - Reference::ClosestPointOnAxis(TestCameras::RayThrough(start), {1, 0, 0});
    CHECK(Distance(gizmo.GetSelection()[0].position, expected) <= 1e-5f);
}
// Local / Global と Pivot / Center も、同じ形の TEST_CASE を書く
```

```csharp
// 5. 統合テスト（受け入れ条件 1）: 軸の画面位置を問い合わせ、そこから入力を送ってドラッグ → GizmoBegin / Update / End が届き、
//    Editor.Core の GizmoSession に通すと、Transform が CPU の式と 1e-5 以内、UndoCount = 1。Local / Global、Pivot / Center の 4 通り。
// 6. Tests/Editor.UiTests/GizmoUiTests.cs（受け入れ条件 2）: 問い合わせた X 軸の位置から実際のマウスでドラッグ → Y と Z の変化が 1e-3 以下。
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 軸方向に 1e-5、Undo 1 回、Local / Global、Pivot / Center | `GizmoControllerTests`、`GizmoSessionTests`、統合テスト | `Build/test-log.txt` |
| 2. 実際のドラッグでほかの軸の変化が 1e-3 以下 | `GizmoUiTests`。送れなければ記録して、統合テストだけで判定する | `Build/test-log.txt`、記録 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- Scene View にギズモが出て、ドラッグで動くことは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- ImGuizmo（master の 105e4fd）を、描画なしの ImGui の文脈で `Manipulate` だけ動かせるか（C++ の単体テストのため）。
- ImGuizmo の行列の向き（列優先）と、`Core/Math.h` の行列（FR-ECS-02）の向きの変換。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **ImGui と ImGuizmo の `.cpp` をビルドするプロジェクト。** [libraries](../../rules/libraries.md) は「使う機能を作るときに決める」としている。ImGui の描画はパス 17（D-RND-01）で、ギズモはエディタ用の処理。おすすめ: ImGui（Win32 と DX12 のバックエンドを含む）と ImGuizmo を RenderPipeline でビルドする。
2. **ギズモ軸の画面位置の問い合わせ。** メッセージの一覧（C §3 が初版）に無い。おすすめ: 問い合わせ `QueryGizmo{viewId}` を足し、応答は中心と各軸の先の画面の座標（物理ピクセル）。
3. **Center の中心。** Pivot / Center の Center が何の中心か決まっていない。おすすめ: 選択したもの全員の AABB を合わせた箱の中心（AABB は FR-SV-03 の「確認したいこと」の 2 と同じ決まり）。
4. **`GizmoCancel` を受けたときのエディタの動き。** 21 3.4 節は切断のときだけを書いている。おすすめ: 切断と同じく開始の値に戻し、Undo を積まず、開始の値を `SetFields` でランタイムへ送る（ランタイムの先の動きを戻すため）。
5. **親と子を両方選んで動かしたとき。** おすすめ: Unity と同じく、選択のうち、ほかの選択の子孫になっているものは動かさない（二重に動くのを防ぐ）。

# FR-PLC-05 移動・回転・拡大の操作手段

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [28_配置](../../仕様書/エディタ/28_配置.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[28_配置](../../仕様書/エディタ/28_配置.md) §2）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節の「ギズモと面への配置」、D-EDT-10、Q-EDT-12、Q-EDT-14、決定記録、規約から作った。

この要件は、3 つの手段をつないで「Undo できる」ことを確かめる要件で、手段そのものはほかの要件で作る。

| 手段 | 作る要件 |
|---|---|
| ギズモ | 移動・回転・拡大ギズモ（FR-SV-05） |
| Inspector の Transform への数値入力 | 基本コンポーネントの Inspector 表示（FR-INS-05） |
| Ctrl+D の複製 | リネーム・複製・削除（FR-HIE-04 の `DuplicateCommand`）。Ctrl+D のキーの割り当ては Unity 互換のショートカット（FR-EDT-07） |

**順番の注意:** Unity 互換のショートカット（FR-EDT-07）は、表でこの要件より後ろにある。この要件では、Ctrl+D が呼ぶ `DuplicateCommand`（FR-HIE-04。Edit メニューと右クリックのメニューからも呼ぶ同じコマンド）を直接実行して確かめる。キーから同じコマンドが呼ばれることは、FR-EDT-07 の受け入れ条件で確かめる。

ここでは、3 つが同じ Undo の仕組み（FR-EDT-08）に正しく積まれ、Undo と Redo で元に戻ることを、まとめて確かめる。足りない部分があれば、その要件の側を直す。ほかの要件のクラスは、それぞれの作業の計画の名前で書いた（`UndoStack`、`UndoTransaction`、`CompositeCommand`（FR-EDT-08）、`SceneDocument`（FR-ECS-06））。FR-SV-05 と FR-HIE-04 の名前は仮の名前で、そちらの作業の計画に合わせる。

### 受け入れ条件（仕様書のまま）

1. Undo できる。

要件の本文: 移動・回転・拡大は、ギズモ（FR-SV-05）、Inspector の Transform への数値入力、Ctrl+D の複製で行う。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| テスト | `Tests/Editor.Tests/Placement/TransformEditUndoTests.cs` | — | 3 つの手段のそれぞれで、Undo 1 回で元に戻り、Redo でやり直せることを確かめる（C# の L1） |
| テスト | `Tests/Editor.UiTests/Placement/TransformEditUndoIntegrationTests.cs`（プロセスをまたぐ統合テストの置き場。D-TST-09） | — | `--null-render` のランタイムとつなぎ、3 つの手段のあとに Undo したとき、ランタイムのワールドも元に戻ることを `DumpWorld`（C §3 の一覧の問い合わせ。メッセージと答えは FR-EDT-03 で作ってある。`DumpWorld{guid}` でそのエンティティの全コンポーネントの値）で確かめる |

- 新しいクラスは作らない。テストで足りない部分が見つかったときだけ、その手段を作る要件のファイルを直す。
- 各手段の Undo のまとめ方は、決まっているとおりにする: ギズモのドラッグは `GizmoEnd` で 1 回（Q-EDT-14、D-EDT-10。`UndoTransaction`）。数値入力は確定（Enter かフォーカスが外れたとき）で 1 回（Q-EDT-12）。Ctrl+D の複製は、階層まるごとを 1 回（エディタは `CompositeCommand`、ランタイムへは `Batch`。21 の 3.4 節と C §3 の一覧）。
- 切断中のギズモのドラッグは取りやめ、Undo を積まない（21 の 3.4 節。FR-EDT-15 の受け入れ条件で確かめる）。

### 手順

1. 3 つの手段がそろっていることを確かめる（表で先にある FR-SV-05、FR-INS-05、FR-HIE-04 の状態が「検証済み」か）。
2. `TransformEditUndoTests` を書く（下の 1〜3）。
3. 統合テストを 1 本書く（下の 4）。この要件の完了の条件に入れる（「決めたこと」の 1）。
4. `Tests\RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Placement/TransformEditUndoTests.cs
public class TransformEditUndoTests
{
    [Fact]   // 1. ギズモ
    public void Gizmo_drag_is_one_undo_step_and_restores_the_begin_value()
    {
        var (scene, entity, undo, runtime) = PlacementFixture.CreateConnected();
        runtime.Raise(new GizmoBegin(entity, "Transform"));
        runtime.Raise(new GizmoUpdate(entity, position: new(1, 0, 0)));
        runtime.Raise(new GizmoUpdate(entity, position: new(2, 0, 0)));
        runtime.Raise(new GizmoEnd(entity, position: new(2, 0, 0)));

        Assert.Equal(1, undo.UndoCount);
        undo.Undo();
        Assert.Equal(new Vector3(0, 0, 0), scene.GetTransform(entity).Position);
        undo.Redo();
        Assert.Equal(new Vector3(2, 0, 0), scene.GetTransform(entity).Position);
    }

    [Fact]   // 2. 数値入力（回転と拡大も同じ形で置く）
    public void Numeric_input_in_the_inspector_is_one_undo_step_per_commit()
    {
        var (scene, entity, undo, inspector) = InspectorFixture.SelectNew("Cube");
        inspector.Transform!.Scale.X.Commit(2.0f);
        Assert.Equal(1, undo.UndoCount);
        undo.Undo();
        Assert.Equal(1.0f, scene.GetTransform(entity).Scale.X);
    }

    [Fact]   // 3. Ctrl+D
    public void Duplicate_with_children_is_one_undo_step_and_redo_restores_the_same_guids()
    {
        var (scene, parent, undo, hierarchy) = PlacementFixture.CreateWithChild();   // parent を選んだ状態
        hierarchy.DuplicateCommand.Execute(null);        // Ctrl+D が呼ぶコマンド（FR-HIE-04）
        var copies = scene.EntitiesCreatedSince(parent);
        Assert.Equal(1, undo.UndoCount);
        undo.Undo();
        Assert.All(copies, copy => Assert.False(scene.Exists(copy)));
        undo.Redo();
        Assert.All(copies, copy => Assert.True(scene.Exists(copy)));   // 同じ GUID で戻る（U-04）
    }
}

// 4. Tests/Editor.UiTests/Placement/TransformEditUndoIntegrationTests.cs（L2）:
//    --null-render の Runtime.exe を起動してつなぎ（絵を確かめないので GPU を使わない。D-TST-10）、
//    1〜3 の操作と Undo のあと、DumpWorld で取ったランタイムの Transform と、エディタのデータが一致する
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。手段がすでに正しく作られていれば、テストは最初から通る。そのときは、わざと Undo を積まない形に一時的に変えて失敗することを確かめ、元に戻す（コミットしない）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Undo できる（3 つの手段） | `TransformEditUndoTests`（C# の L1） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| ランタイムのワールドも戻る（完了の条件に入れる） | 上の 4 の統合テスト（L2） | `Build/test-results.txt` の統合テストの行 |

### 実装で確かめること

- ギズモの `GizmoEnd` のあとのエコーバック（エディタが `SetFields` で確定の値を送る）と Undo が、ランタイムの値を二重に動かさないか（21 の 3.4 節）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 統合テスト（上の 4）を、この要件の完了の条件に入れる（エディタのデータだけが戻ってランタイムが戻らない失敗を見つけるため）。置き場は `Tests/Editor.UiTests/`（D-TST-09）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. 統合テストの `DumpWorld` は、FR-EDT-03 で作る問い合わせ（notes C §3 の一覧。`DumpWorld{guid}` の答えはそのエンティティの全コンポーネントの値の `json`）を使う。

using System.Numerics;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Placement;

// FR-PLC-05: 移動・回転・拡大の 3 つの手段（ギズモ、Inspector の数値入力、Ctrl+D の複製）が、
// それぞれ Undo 1 回で元に戻り、Redo でやり直せること。
public sealed class TransformEditUndoTests
{
    private static GizmoEntityState State(EntityId id, Vector3 position)
    {
        return new GizmoEntityState
        {
            Guid = id.ToString(),
            LocalPosition = ViewCameraState.WriteVector3(position),
            LocalRotation = ViewCameraState.WriteQuaternion(Quaternion.Identity),
            LocalScale = ViewCameraState.WriteVector3(Vector3.One),
        };
    }

    // 1. ギズモ: ドラッグは GizmoEnd で 1 回。Undo で開始の値、Redo で終了の値に戻る。
    [Fact]
    public void Gizmo_drag_is_one_undo_step_and_restores_the_begin_value()
    {
        var (document, cube) = SDEngine.Editor.Tests.Undo.TestScenes.OneEntity();
        var stack = new UndoStack();
        var session = new GizmoSession(document, stack, new FakeRuntimeChannel(connected: true));

        session.OnBegin(new GizmoBegin { Session = 1, Tool = GizmoTool.Move, Space = GizmoSpace.Global, Entities = [State(cube, Vector3.Zero)] });
        session.OnUpdate(new GizmoUpdate { Session = 1, Entities = [State(cube, new Vector3(1, 0, 0))] });
        session.OnUpdate(new GizmoUpdate { Session = 1, Entities = [State(cube, new Vector3(2, 0, 0))] });
        session.OnEnd(new GizmoEnd { Session = 1, Entities = [State(cube, new Vector3(2, 0, 0))] });

        Assert.Equal(1, stack.UndoCount);
        stack.Undo();
        Assert.Equal([0.0, 0, 0], SDEngine.Editor.Tests.Undo.TestScenes.Position(document, cube));
        Assert.Equal(0, stack.UndoCount);
        stack.Redo();
        Assert.Equal([2.0, 0, 0], SDEngine.Editor.Tests.Undo.TestScenes.Position(document, cube));
        Assert.Equal(1, stack.UndoCount);
    }

    // 2. 数値入力: 位置、回転、拡大のどれも、確定 1 回が Undo 1 回分。
    [Fact]
    public void Numeric_input_in_the_inspector_is_one_undo_step_per_commit()
    {
        var (scene, entity, undo, inspector) = InspectorFixture.SelectNew("Cube");

        inspector.Transform!.Position.Y.Commit(3.0f);
        Assert.Equal(1, undo.UndoCount);
        inspector.Transform!.Rotation.Z.Commit(90.0f);
        Assert.Equal(2, undo.UndoCount);
        inspector.Transform!.Scale.X.Commit(2.0f);
        Assert.Equal(3, undo.UndoCount);

        Assert.Equal(2.0f, scene.GetTransform(entity).LocalScale.X);
        undo.Undo();
        Assert.Equal(1.0f, scene.GetTransform(entity).LocalScale.X);
        undo.Undo();
        Assert.Equal(Quaternion.Identity, scene.GetTransform(entity).LocalRotation);
        undo.Undo();
        Assert.Equal(0.0f, scene.GetTransform(entity).LocalPosition.Y);

        undo.Redo();
        undo.Redo();
        undo.Redo();
        Assert.Equal(3.0f, scene.GetTransform(entity).LocalPosition.Y);
        Assert.Equal(2.0f, scene.GetTransform(entity).LocalScale.X);
    }

    // 3. Ctrl+D: 階層まるごとの複製が Undo 1 回分。Redo で同じ GUID で戻る。
    [Fact]
    public void Duplicate_with_children_is_one_undo_step_and_redo_restores_the_same_guids()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        var selection = new SelectionService();
        var stack = new UndoStack();
        selection.Set([ids["A"]], ids["A"]);
        var before = document.EntityCount;

        new DuplicateCommand(document, selection, stack).Execute(null);

        Assert.Equal(1, stack.UndoCount);
        var copy = Assert.Single(selection.Selected);
        var created = document.Entities().Select(entity => entity.Id).Where(id => !ids.Values.Contains(id)).ToList();
        Assert.Equal(2, created.Count);
        Assert.Contains(copy, created);
        Assert.Equal(before + 2, document.EntityCount);

        stack.Undo();
        Assert.All(created, id => Assert.False(document.Contains(id)));
        Assert.Equal(before, document.EntityCount);
        stack.Redo();
        Assert.All(created, id => Assert.True(document.Contains(id)));
        Assert.Equal(before + 2, document.EntityCount);
    }
}

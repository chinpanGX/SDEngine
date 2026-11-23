using System.Numerics;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-HIE-02: Hierarchy のドラッグ＆ドロップ（コマンドの C# テスト。画面の操作は UI 自動化に載せない）。
public sealed class HierarchyDropTests
{
    // 1
    [Fact]
    public void DroppingIntoARowMakesTheLastChildAndUndoRestores()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B(B1))");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["A"]], ids["B"], DropPosition.Inside);
        Assert.Equal([ids["B1"], ids["A"]], document.Children(ids["B"]));
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"]], document.Children(ids["Root"]));
        stack.Redo();
        Assert.Equal(ids["B"], document.Parent(ids["A"]));
    }

    // 2
    [Fact]
    public void DroppingAboveARowReordersSiblings()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C)");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["C"]], ids["A"], DropPosition.Above);
        Assert.Equal([ids["C"], ids["A"], ids["B"]], document.Children(ids["Root"]));
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"], ids["C"]], document.Children(ids["Root"]));
    }

    [Fact]
    public void DroppingBelowARowMakesTheNextSiblingAndUndoRestores()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C)");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["A"]], ids["B"], DropPosition.Below);
        Assert.Equal([ids["B"], ids["A"], ids["C"]], document.Children(ids["Root"]));
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"], ids["C"]], document.Children(ids["Root"]));
    }

    [Fact]
    public void DroppingBelowARootRowAddsARootAfterIt()
    {
        var (document, ids) = TestScenes.Tree("R1(A),R2");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["A"]], ids["R1"], DropPosition.Below);
        Assert.Equal([ids["R1"], ids["A"], ids["R2"]], document.Roots);
        Assert.Null(document.Parent(ids["A"]));
        stack.Undo();
        Assert.Equal([ids["R1"], ids["R2"]], document.Roots);
        Assert.Equal(ids["R1"], document.Parent(ids["A"]));
    }

    [Fact]
    public void DroppingOnNothingMakesTheLastRoot()
    {
        var (document, ids) = TestScenes.Tree("R1(A,B),R2");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["A"]], null, DropPosition.Root);
        Assert.Equal([ids["R1"], ids["R2"], ids["A"]], document.Roots);
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"]], document.Children(ids["R1"]));
    }

    // 3
    [Fact]
    public void MovingSeveralEntitiesIsOneUndo()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C(C1))");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["A"], ids["B"]], ids["C"], DropPosition.Inside);
        Assert.Equal(1, stack.UndoCount);
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"], ids["C"]], document.Children(ids["Root"]));
    }

    // 4
    [Fact]
    public void CannotDropIntoItselfOrItsDescendant()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1))");
        var drop = new HierarchyDrop(document, new UndoStack());
        Assert.False(drop.CanDrop([ids["A"]], ids["A"], DropPosition.Inside));
        Assert.False(drop.CanDrop([ids["A"]], ids["A1"], DropPosition.Inside));
    }

    [Fact]
    public void CannotDropNextToItselfOrInsideItsSubtree()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        var stack = new UndoStack();
        var drop = new HierarchyDrop(document, stack);
        Assert.False(drop.CanDrop([ids["A"]], ids["A"], DropPosition.Above));
        Assert.False(drop.CanDrop([ids["A"]], ids["A1"], DropPosition.Below));
        Assert.False(drop.Drop([ids["A"]], ids["A1"], DropPosition.Inside));
        Assert.Equal(0, stack.UndoCount);
        Assert.True(drop.CanDrop([ids["A"]], ids["B"], DropPosition.Above));
        Assert.True(drop.CanDrop([ids["A1"]], null, DropPosition.Root));
        Assert.False(drop.CanDrop([], ids["B"], DropPosition.Inside));
    }

    [Fact]
    public void DroppingWithoutChangeDoesNothing()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var stack = new UndoStack();
        var drop = new HierarchyDrop(document, stack);
        Assert.False(drop.Drop([ids["A"]], ids["B"], DropPosition.Above));
        Assert.False(drop.Drop([ids["B"]], ids["A"], DropPosition.Below));
        Assert.False(drop.Drop([ids["Root"]], null, DropPosition.Root));
        Assert.Equal(0, stack.UndoCount);
    }

    [Fact]
    public void ASourceInsideAnotherSourceMovesWithIt()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B,C)");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["A1"], ids["A"]], ids["C"], DropPosition.Inside);
        Assert.Equal([ids["B"], ids["C"]], document.Children(ids["Root"]));
        Assert.Equal([ids["A"]], document.Children(ids["C"]));
        Assert.Equal([ids["A1"]], document.Children(ids["A"]));
    }

    // 5
    [Fact]
    public void MoveIsSentAsReparentAndManyAsOneBatch()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var (document, ids) = TestScenes.Tree("Root(A,B,C)");
        using var builder = new EditCommandBuilder(document, channel);
        new HierarchyDrop(document, new UndoStack()).Drop([ids["A"], ids["B"]], ids["C"], DropPosition.Inside);
        var batch = Assert.Single(channel.Sent<Batch>());
        Assert.Equal([Reparent.MessageType, Reparent.MessageType], batch.Commands!.Select(item => item.Type));
        Assert.Single(channel.SentEnvelopes);
    }

    [Fact]
    public void OneMoveWithoutTransformIsSentAsOneReparent()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        using var builder = new EditCommandBuilder(document, channel);
        new HierarchyDrop(document, new UndoStack()).Drop([ids["A"]], ids["B"], DropPosition.Inside);
        var reparent = Assert.Single(channel.Sent<Reparent>());
        Assert.Equal(ids["B"].ToString(), reparent.Parent);
        Assert.Equal(0, reparent.Index);
    }

    // 6
    [Fact]
    public void ReparentKeepsTheWorldTransform()
    {
        var (document, a, b, originalA) = TransformedScene();
        var stack = new UndoStack();
        var worldBefore = World(document, a);

        new HierarchyDrop(document, stack).Drop([a], b, DropPosition.Inside);

        Assert.True(Matrix4x4.Decompose(World(document, a), out var scale, out var rotation, out var position));
        Assert.Equal(1f, position.X, 1e-5f);
        Assert.Equal(0f, position.Y, 1e-5f);
        Assert.Equal(0f, position.Z, 1e-5f);
        Assert.True(Quaternion.Dot(Quaternion.Identity, rotation) > 1 - 1e-5f);
        Assert.Equal(1f, scale.X, 1e-5f);
        Assert.Equal(1f, scale.Y, 1e-5f);
        Assert.Equal(1f, scale.Z, 1e-5f);
        AssertMatrixClose(worldBefore, World(document, a));
        // ローカルは B から見た値（B の拡大 2 の逆で 1/2、位置は B の原点からの差 (-9,0,0) を拡大 2 で割った長さ 4.5）
        var local = new TransformView(document.Find(a)!.FindComponent("Transform")!);
        Assert.Equal(0.5f, local.LocalScale.X, 1e-5f);
        Assert.Equal(4.5f, local.LocalPosition.Length(), 1e-4f);

        stack.Undo();

        var restored = new TransformView(document.Find(a)!.FindComponent("Transform")!);
        Assert.Equal(originalA.LocalPosition, restored.LocalPosition);
        Assert.Equal(originalA.LocalRotation, restored.LocalRotation);
        Assert.Equal(originalA.LocalScale, restored.LocalScale);
        Assert.Equal(document.Roots[0], document.Parent(a));
    }

    [Fact]
    public void ReorderingUnderTheSameParentDoesNotTouchTheTransform()
    {
        var (document, a, _, originalA) = TransformedScene();
        var channel = new FakeRuntimeChannel(connected: true);
        using var builder = new EditCommandBuilder(document, channel);

        new HierarchyDrop(document, new UndoStack()).Drop([a], document.Find(a)!.Parent, DropPosition.Inside);

        Assert.Empty(channel.Sent<SetFields>());
        var local = new TransformView(document.Find(a)!.FindComponent("Transform")!);
        Assert.Equal(originalA.LocalPosition, local.LocalPosition);
    }

    [Fact]
    public void ReparentWithTransformIsOneBatchOfReparentAndSetFields()
    {
        var (document, a, b, _) = TransformedScene();
        var channel = new FakeRuntimeChannel(connected: true);
        using var builder = new EditCommandBuilder(document, channel);
        var stack = new UndoStack();

        new HierarchyDrop(document, stack).Drop([a], b, DropPosition.Inside);
        stack.Undo();

        var batches = channel.Sent<Batch>();
        Assert.Equal(2, batches.Count);
        Assert.All(batches, batch => Assert.Equal([Reparent.MessageType, SetFields.MessageType], batch.Commands!.Select(item => item.Type)));
        Assert.Equal(2, channel.SentEnvelopes.Count);
    }

    // 7
    [Fact]
    public void SeveralEntitiesKeepTheHierarchyOrderNotTheSelectionOrder()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C(C1))");
        new HierarchyDrop(document, new UndoStack()).Drop([ids["B"], ids["A"]], ids["C"], DropPosition.Inside);
        Assert.Equal([ids["C1"], ids["A"], ids["B"]], document.Children(ids["C"]));
    }

    [Fact]
    public void SeveralEntitiesDroppedAboveOrBelowKeepTheirOrder()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C,D)");
        var stack = new UndoStack();
        var drop = new HierarchyDrop(document, stack);

        drop.Drop([ids["D"], ids["A"]], ids["B"], DropPosition.Above);
        Assert.Equal([ids["A"], ids["D"], ids["B"], ids["C"]], document.Children(ids["Root"]));
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"], ids["C"], ids["D"]], document.Children(ids["Root"]));

        drop.Drop([ids["D"], ids["A"]], ids["B"], DropPosition.Below);
        Assert.Equal([ids["B"], ids["A"], ids["D"], ids["C"]], document.Children(ids["Root"]));
    }

    private static (SceneDocument Document, EntityId A, EntityId B, TransformView OriginalA) TransformedScene()
    {
        // Root(A, B)。B は位置 (10, 0, 0)、Y 軸 90 度、拡大 2。A は位置 (1, 0, 0)
        var schema = SampleScenes.LoadSchema();
        var document = new SceneDocument();
        var root = EntityId.NewId();
        var a = EntityId.NewId();
        var b = EntityId.NewId();
        var halfTurn = MathF.Sqrt(0.5f);
        document.CreateEntity(root, null, 0, [SampleScenes.Info(schema, "Root"), SampleScenes.Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1])]);
        document.CreateEntity(a, root, 0, [SampleScenes.Info(schema, "A"), SampleScenes.Transform(schema, [1, 0, 0], [0, 0, 0, 1], [1, 1, 1])]);
        document.CreateEntity(b, root, 1, [SampleScenes.Info(schema, "B"), SampleScenes.Transform(schema, [10, 0, 0], [0, halfTurn, 0, halfTurn], [2, 2, 2])]);
        var original = new TransformView(SampleScenes.Transform(schema, [1, 0, 0], [0, 0, 0, 1], [1, 1, 1]));
        return (document, a, b, original);
    }

    private static Matrix4x4 World(SceneDocument document, EntityId id)
    {
        var world = Matrix4x4.Identity;
        for (EntityId? current = id; current is { } entity; current = document.Parent(entity))
        {
            var view = new TransformView(document.Find(entity)!.FindComponent("Transform")!);
            world *= Matrix4x4.CreateScale(view.LocalScale)
                * Matrix4x4.CreateFromQuaternion(view.LocalRotation)
                * Matrix4x4.CreateTranslation(view.LocalPosition);
        }
        return world;
    }

    private static void AssertMatrixClose(Matrix4x4 expected, Matrix4x4 actual)
    {
        Assert.Equal(expected.M11, actual.M11, 1e-4f);
        Assert.Equal(expected.M12, actual.M12, 1e-4f);
        Assert.Equal(expected.M13, actual.M13, 1e-4f);
        Assert.Equal(expected.M21, actual.M21, 1e-4f);
        Assert.Equal(expected.M22, actual.M22, 1e-4f);
        Assert.Equal(expected.M23, actual.M23, 1e-4f);
        Assert.Equal(expected.M31, actual.M31, 1e-4f);
        Assert.Equal(expected.M32, actual.M32, 1e-4f);
        Assert.Equal(expected.M33, actual.M33, 1e-4f);
        Assert.Equal(expected.M41, actual.M41, 1e-4f);
        Assert.Equal(expected.M42, actual.M42, 1e-4f);
        Assert.Equal(expected.M43, actual.M43, 1e-4f);
    }
}

using System.Numerics;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>Project の Prefab を Hierarchy と Scene View へ落として、インスタンスを置く。</summary>
public sealed class PrefabPlacementTests
{
    /// <summary>Box（子に Lid）の Prefab がプロジェクトにあり、シーンには Parent だけがある状態。</summary>
    private sealed class Rig : IDisposable
    {
        public PrefabTestContext Context { get; } = new();
        public SelectionService Selection { get; } = new();
        public FakeRuntimeChannel Channel { get; } = new(connected: true);
        public bool RuntimeAvailable { get; set; } = true;
        public CreatedAsset Asset { get; }
        public HierarchyDropHandler Hierarchy { get; }
        public ModelDropPlacer SceneView { get; }

        public Rig()
        {
            Context.Add("Box");
            Context.Add("Lid", "Box");
            Asset = Context.Creator.CreateFromEntity(Context.Entity("Box"), "Assets")!.Value;
            // Prefab にした元のエンティティは消して、落としたものだけを数える。
            Context.Scene.DestroyEntity(Context.Entity("Box").Id);
            Context.Add("Parent");

            var prefabs = new PrefabInstantiator(
                Context.Scene, Selection, Context.Undo, Context.Files.Database, PrefabTestContext.Schema, Context.Warnings.Add);
            var queries = new RuntimeQueryService(Channel);
            string? PathOfGuid(string guid) => guid == Asset.Guid.ToString() ? Asset.Path : null;
            Hierarchy = new HierarchyDropHandler(
                Context.Scene,
                queries,
                new ModelEntityBuilder(Context.Scene, Selection, Context.Undo, PrefabTestContext.Schema, _ => [], Context.Warnings.Add),
                PathOfGuid,
                () => RuntimeAvailable,
                () => RuntimeAvailable,
                Context.Warnings.Add,
                prefabs);
            SceneView = new ModelDropPlacer(
                Context.Scene, Selection, Context.Undo, PrefabTestContext.Schema, queries, PathOfGuid, _ => [],
                () => RuntimeAvailable, Context.Warnings.Add, prefabs);
        }

        public AssetDragData Drag => new(Asset.Guid, AssetDragData.MainAssetFileId, "Prefab");

        public void AnswerPick(Vector3 position)
        {
            var query = Channel.SentEnvelopes.Single(envelope => envelope.Kind == EnvelopeKind.Query);
            Assert.Equal(PickAt.MessageType, query.Type);
            Channel.RaiseMessage(
                Envelope.Create(
                    EnvelopeKind.Response, PickAtResult.MessageType,
                    new PickAtResult { Hit = true, Position = ViewCameraState.WriteVector3(position) })
                    with { Corr = query.Corr, Ok = true });
        }

        public void Dispose()
        {
            Context.Dispose();
        }
    }

    private static Vector3 Position(EntityData entity) =>
        new TransformView(entity.FindComponent(TransformView.TypeName)!).LocalPosition;

    [Fact]
    public async Task DropOnHierarchy_CreatesInstanceUnderParent_UndoRemoves()
    {
        using var rig = new Rig();
        var context = rig.Context;
        var parent = context.Entity("Parent").Id;
        var prefab = context.ReadPrefab(rig.Asset.Path);
        // ファイルから読むので、ランタイムが止まっていても落とせる。
        rig.RuntimeAvailable = false;
        Assert.True(rig.Hierarchy.CanDrop(rig.Drag, parent));

        var root = await rig.Hierarchy.DropAsync(rig.Drag, parent);

        Assert.NotNull(root);
        Assert.Empty(rig.Channel.SentEnvelopes);
        var box = context.Scene.Find(Assert.Single(context.Entity("Parent").Children))!;
        Assert.Equal(root, box.Id);
        Assert.Equal("Box", PrefabTestContext.NameOf(box));
        Assert.Equal(Position(prefab.Root), Position(box));
        Assert.Equal(rig.Asset.Guid.ToString(), box.PrefabLink!.Instance.SourcePrefab);
        var lid = context.Scene.Find(Assert.Single(box.Children))!;
        Assert.Equal("Lid", PrefabTestContext.NameOf(lid));
        Assert.Same(box.PrefabLink.Instance, lid.PrefabLink!.Instance);
        Assert.Equal([root.Value], rig.Selection.Selected);
        // シーンを書いて読み戻しても、同じ親の下のインスタンスのまま。
        var reloaded = context.Reload().Single(entity => entity.Id == root);
        Assert.Equal(parent, reloaded.Parent);
        Assert.NotNull(reloaded.PrefabLink);

        Assert.Equal("Place Box", context.Undo.NextUndoName);
        context.Undo.Undo();

        Assert.Empty(context.Entity("Parent").Children);
        Assert.False(context.Scene.Contains(root.Value));
        Assert.Equal(1, context.Scene.EntityCount);

        // Redo で、同じインスタンスが同じ親の下に戻る。
        context.Undo.Redo();
        Assert.Equal(root, Assert.Single(context.Entity("Parent").Children));
        Assert.NotNull(context.Scene.Find(root.Value)!.PrefabLink);
    }

    [Fact]
    public async Task DropOnHierarchy_OnEmptySpace_PutsTheInstanceAtTheTopLevel()
    {
        using var rig = new Rig();

        var root = await rig.Hierarchy.DropAsync(rig.Drag, null);

        Assert.Null(rig.Context.Scene.Find(root!.Value)!.Parent);
        Assert.Equal(3, rig.Context.Scene.EntityCount);
    }

    [Fact]
    public async Task DropOnHierarchy_Twice_MakesTwoSeparateInstances()
    {
        using var rig = new Rig();
        var parent = rig.Context.Entity("Parent").Id;

        var first = await rig.Hierarchy.DropAsync(rig.Drag, parent);
        var second = await rig.Hierarchy.DropAsync(rig.Drag, parent);

        Assert.NotEqual(first, second);
        Assert.Equal(2, rig.Context.Scene.Find(parent)!.Children.Count);
    }

    [Fact]
    public async Task DropOnHierarchy_OfABrokenPrefabFile_PlacesNothingAndWarns()
    {
        using var rig = new Rig();
        rig.Context.Files.Write(rig.Asset.Path, "壊れた中身");
        var undoCount = rig.Context.Undo.UndoCount;

        Assert.Null(await rig.Hierarchy.DropAsync(rig.Drag, null));

        Assert.Equal(1, rig.Context.Scene.EntityCount);
        Assert.Single(rig.Context.Warnings);
        Assert.Equal(undoCount, rig.Context.Undo.UndoCount);
    }

    [Fact]
    public async Task DropOnSceneView_PlacesRootAtHitPoint()
    {
        using var rig = new Rig();
        var context = rig.Context;
        var hit = new Vector3(1, 0, 2);

        var task = rig.SceneView.PlaceAsync(new DropOnView { ViewId = 0, Guid = rig.Asset.Guid.ToString(), X = 120, Y = 80 });
        Assert.Equal(PickMode.Depth, rig.Channel.LastSent<PickAt>().Mode);
        Assert.Equal((120, 80), (rig.Channel.LastSent<PickAt>().X, rig.Channel.LastSent<PickAt>().Y));
        rig.AnswerPick(hit);
        var root = await task;

        var box = context.Scene.Find(root!.Value)!;
        Assert.Null(box.Parent);
        Assert.Equal("Box", PrefabTestContext.NameOf(box));
        Assert.Equal(hit, Position(box));
        Assert.Single(box.Children);
        // 位置はインスタンスの上書きとして持つので、シーンを書いて読み戻しても同じ。
        Assert.Equal(hit, Position(context.Reload().Single(entity => entity.Id == root)));

        context.Undo.Undo();

        Assert.Equal(1, context.Scene.EntityCount);
    }

    [Fact]
    public async Task DropOnSceneView_WhileTheRuntimeIsStopped_DoesNothingAndSendsNoQuery()
    {
        using var rig = new Rig { RuntimeAvailable = false };

        Assert.Null(await rig.SceneView.PlaceAsync(new DropOnView { ViewId = 0, Guid = rig.Asset.Guid.ToString(), X = 1, Y = 1 }));

        Assert.Empty(rig.Channel.SentEnvelopes);
        Assert.Equal(1, rig.Context.Scene.EntityCount);
    }
}

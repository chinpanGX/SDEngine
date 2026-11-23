using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests;

public class SceneDocumentChangedTests
{
    private static readonly EntityId A = EntityId.Parse("000000000000000000000000000000a1");
    private static readonly EntityId B = EntityId.Parse("000000000000000000000000000000b2");
    private static readonly EntityId C = EntityId.Parse("000000000000000000000000000000c3");

    private readonly SchemaDocument _schema = SampleScenes.LoadSchema();

    /// <summary>1 回の API の呼び出しで Changed が 1 回だけ出ることも確かめるため、呼び出しごとの通知を集める。</summary>
    private static List<IReadOnlyList<SceneChange>> Record(SceneDocument scene)
    {
        var calls = new List<IReadOnlyList<SceneChange>>();
        scene.Changed += (_, args) => calls.Add(args.Changes);
        return calls;
    }

    private ComponentData Transform()
    {
        return ComponentData.CreateDefault(_schema, "Transform");
    }

    [Fact]
    public void CreateEntity_RaisesChangedOnceWithEntityCreated()
    {
        var scene = new SceneDocument();
        var calls = Record(scene);

        scene.CreateEntity(A, null, 0, [Transform()]);
        scene.CreateEntity(B, A, 5, []);

        Assert.Equal(2, calls.Count);
        Assert.Equal([new EntityCreated(A, null, 0)], calls[0]);
        Assert.Equal([new EntityCreated(B, A, 0)], calls[1]);
        Assert.Equal([A], scene.Roots);
        Assert.Equal([B], scene.Find(A)!.Children);
        Assert.Equal(A, scene.Find(B)!.Parent);
    }

    [Fact]
    public void CreateEntity_InsertsAtTheIndexAndClampsAtTheEnd()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, []);
        scene.CreateEntity(B, null, 0, []);
        scene.CreateEntity(C, null, 99, []);

        Assert.Equal([B, A, C], scene.Roots);
    }

    [Fact]
    public void CreateEntity_RejectsADuplicateIdAndAMissingParentWithoutRaising()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, []);
        var calls = Record(scene);

        Assert.Throws<ArgumentException>(() => scene.CreateEntity(A, null, 0, []));
        Assert.Throws<KeyNotFoundException>(() => scene.CreateEntity(B, C, 0, []));
        Assert.Empty(calls);
        Assert.Equal(1, scene.EntityCount);
    }

    [Fact]
    public void DestroyEntity_RaisesOnceAndReportsEveryDescendant()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, []);
        scene.CreateEntity(B, A, 0, []);
        scene.CreateEntity(C, B, 0, []);
        var calls = Record(scene);

        scene.DestroyEntity(B);

        var call = Assert.Single(calls);
        Assert.Equal([new EntityDestroyed(B), new EntityDestroyed(C)], call);
        Assert.Equal(1, scene.EntityCount);
        Assert.Empty(scene.Find(A)!.Children);
    }

    [Fact]
    public void Reparent_RaisesOnceWithOldAndNewParentAndTheFinalIndex()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, []);
        scene.CreateEntity(B, null, 1, []);
        scene.CreateEntity(C, A, 0, []);
        var calls = Record(scene);

        scene.Reparent(C, B, 3);
        scene.Reparent(C, null, 0);
        scene.Reparent(A, null, 5);

        Assert.Equal(3, calls.Count);
        Assert.Equal([new EntityReparented(C, A, B, 0)], calls[0]);
        Assert.Equal([new EntityReparented(C, B, null, 0)], calls[1]);
        Assert.Equal([new EntityReparented(A, null, null, 2)], calls[2]);
        Assert.Equal([C, B, A], scene.Roots);
    }

    [Fact]
    public void Reparent_UnderItsOwnDescendant_ThrowsAndChangesNothing()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, []);
        scene.CreateEntity(B, A, 0, []);
        var calls = Record(scene);

        Assert.Throws<InvalidOperationException>(() => scene.Reparent(A, B, 0));
        Assert.Throws<InvalidOperationException>(() => scene.Reparent(A, A, 0));

        Assert.Empty(calls);
        Assert.Equal([A], scene.Roots);
        Assert.Equal([B], scene.Find(A)!.Children);
    }

    [Fact]
    public void AddComponentAndRemoveComponent_RaiseOnceEach()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, []);
        var calls = Record(scene);

        scene.AddComponent(A, Transform());
        scene.RemoveComponent(A, "Transform");

        Assert.Equal([new ComponentAdded(A, "Transform")], calls[0]);
        Assert.Equal([new ComponentRemoved(A, "Transform")], calls[1]);
        Assert.Empty(scene.Find(A)!.Components);
        Assert.Throws<KeyNotFoundException>(() => scene.RemoveComponent(A, "Transform"));
    }

    [Fact]
    public void AddComponent_OfATypeTheEntityHas_Throws()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, [Transform()]);

        Assert.Throws<ArgumentException>(() => scene.AddComponent(A, Transform()));
    }

    [Fact]
    public void SetFields_RaisesOnceWithThePathsAndWritesTheValues()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, [Transform()]);
        var calls = Record(scene);

        scene.SetFields(A, "Transform", [
            ("localPosition.1", JsonValue.Create(7.0)),
            ("localScale", new JsonArray(2.0, 2.0, 2.0)),
        ]);

        var call = Assert.Single(calls);
        var changed = Assert.IsType<FieldsChanged>(Assert.Single(call));
        Assert.Equal(A, changed.Id);
        Assert.Equal("Transform", changed.TypeName);
        Assert.Equal(["localPosition.1", "localScale"], changed.Paths);
        var transform = scene.Find(A)!.FindComponent("Transform")!;
        var view = new TransformView(transform);
        Assert.Equal(new System.Numerics.Vector3(0, 7, 0), view.LocalPosition);
        Assert.Equal(new System.Numerics.Vector3(2, 2, 2), view.LocalScale);
    }

    [Fact]
    public void SetFields_WithAnUnknownFieldOrPath_ChangesNothingAndRaisesNothing()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, [Transform()]);
        var calls = Record(scene);

        Assert.Throws<KeyNotFoundException>(() => scene.SetFields(A, "Transform", [
            ("localScale", new JsonArray(3.0, 3.0, 3.0)),
            ("nothing", JsonValue.Create(1)),
        ]));
        Assert.Throws<KeyNotFoundException>(() => scene.SetFields(A, "Transform", [("localPosition.9", JsonValue.Create(1.0))]));

        Assert.Empty(calls);
        Assert.Equal(
            new System.Numerics.Vector3(1, 1, 1), new TransformView(scene.Find(A)!.FindComponent("Transform")!).LocalScale);
    }

    [Fact]
    public void ReplaceAll_RaisesDocumentReplacedOnceAndRebuildsTheOrder()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(C, null, 0, []);
        var calls = Record(scene);

        scene.ReplaceAll([
            new EntityData(A, null, []),
            new EntityData(B, A, []),
            new EntityData(C, null, []),
        ]);

        Assert.Equal([new DocumentReplaced()], Assert.Single(calls));
        Assert.Equal([A, C], scene.Roots);
        Assert.Equal([B], scene.Find(A)!.Children);
        Assert.Equal([A, B, C], scene.Entities().Select(entity => entity.Id));
    }

    [Fact]
    public void ReplaceAll_WithABrokenTree_ThrowsAndKeepsTheOldContent()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(C, null, 0, []);

        Assert.Throws<ArgumentException>(() => scene.ReplaceAll([new EntityData(A, B, [])]));
        Assert.Throws<ArgumentException>(() => scene.ReplaceAll([new EntityData(A, B, []), new EntityData(B, A, [])]));
        Assert.Throws<ArgumentException>(() => scene.ReplaceAll([new EntityData(A, null, []), new EntityData(A, null, [])]));

        Assert.Equal([C], scene.Roots);
    }

    [Fact]
    public void IsDirtyAndDisplayName_FollowTheChangesAndTheFilePath()
    {
        var scene = new SceneDocument();
        Assert.False(scene.IsDirty);
        Assert.Equal("Untitled", scene.DisplayName);
        Assert.Null(scene.FilePath);

        scene.CreateEntity(A, null, 0, []);
        Assert.True(scene.IsDirty);
        scene.MarkSaved();
        Assert.False(scene.IsDirty);

        scene.FilePath = @"C:\Work\Scenes\Level1.scene";
        Assert.Equal("Level1", scene.DisplayName);

        scene.DestroyEntity(A);
        Assert.True(scene.IsDirty);
    }

    [Fact]
    public void Entities_AreInDepthFirstOrder()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(A, null, 0, []);
        scene.CreateEntity(C, null, 1, []);
        scene.CreateEntity(B, A, 0, []);

        Assert.Equal([A, B, C], scene.Entities().Select(entity => entity.Id));
    }
}

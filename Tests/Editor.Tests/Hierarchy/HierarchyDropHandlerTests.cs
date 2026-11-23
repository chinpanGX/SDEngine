using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Hierarchy;

/// <summary>FR-PRJ-02: Project から Hierarchy へのモデルのドロップ（作成と Undo、受ける種類、親、ランタイム停止中）。</summary>
public sealed class HierarchyDropHandlerTests
{
    private const string ModelGuid = "b4a11e10000000000000000000000001";
    private const string TextureGuid = "b4a11e10000000000000000000000002";
    private const string ModelPath = "Assets/Models/barrel.gltf";
    private const string TexturePath = "Assets/Textures/brick.png";

    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    private sealed class Rig
    {
        public SceneDocument Document { get; } = new();
        public UndoStack Stack { get; } = new();
        public SelectionService Selection { get; } = new();
        public FakeRuntimeChannel Channel { get; } = new(connected: true);
        public List<string> Warnings { get; } = [];
        public List<string> Notices { get; } = [];
        public bool RuntimeAvailable { get; set; } = true;
        public HierarchyDropHandler Handler { get; }

        public Rig()
        {
            var builder = new ModelEntityBuilder(
                Document,
                Selection,
                Stack,
                Schema,
                _ => [new MetaSubAsset("Mesh", "barrel", 4300000), new MetaSubAsset("Material", "hexagons_medieval", 2100000)],
                Warnings.Add);
            Handler = new HierarchyDropHandler(
                Document,
                new RuntimeQueryService(Channel),
                builder,
                guid => guid switch { ModelGuid => ModelPath, TextureGuid => TexturePath, _ => null },
                () => RuntimeAvailable,
                () =>
                {
                    if (!RuntimeAvailable)
                    {
                        Notices.Add("ランタイムを起動してください");
                    }
                    return RuntimeAvailable;
                },
                Warnings.Add);
        }

        // 偽物のランタイム: ノード構成の問い合わせに、固定の値で答える。
        public void Answer(JsonArray nodes, bool found = true)
        {
            foreach (var query in Channel.SentEnvelopes.Where(e => e.Kind == EnvelopeKind.Query && e.Type == QueryNodeTree.MessageType).ToList())
            {
                Channel.RaiseMessage(
                    Envelope.Create(
                        EnvelopeKind.Response,
                        QueryNodeTreeResult.MessageType,
                        new QueryNodeTreeResult
                        {
                            Found = found,
                            Error = found ? "" : "読めない",
                            Nodes = nodes,
                            Meshes = new JsonArray(new JsonObject { ["index"] = 0, ["name"] = "barrel", ["materials"] = new JsonArray(0) }),
                            Materials = new JsonArray(new JsonObject { ["index"] = 0, ["name"] = "hexagons_medieval" }),
                        }) with { Corr = query.Corr, Ok = true });
            }
        }

        public EntityId AddEntity(string name)
        {
            var id = EntityId.NewId();
            Stack.Execute(new CreateEntityCommand(Document, id, null, name, []));
            Stack.Clear();
            return id;
        }
    }

    private static AssetDragData Model(long fileId = AssetDragData.MainAssetFileId) =>
        new(AssetGuid.Parse(ModelGuid), fileId, AssetTypeResolver.Model);

    private static JsonObject Node(string name, int parent, int mesh, Vector3 translation) => new()
    {
        ["index"] = 0,
        ["name"] = name,
        ["parent"] = parent,
        ["mesh"] = mesh,
        ["translation"] = ViewCameraState.WriteVector3(translation),
        ["rotation"] = ViewCameraState.WriteQuaternion(Quaternion.Identity),
        ["scale"] = ViewCameraState.WriteVector3(Vector3.One),
    };

    private static Vector3 Position(SceneDocument document, EntityId id) =>
        new TransformView(document.Find(id)!.FindComponent(TransformView.TypeName)!).LocalPosition;

    [Fact]
    public async Task Drop_OnEmptySpace_CreatesTheHierarchyAtTheTopLevel_KeepingTheRootValue()
    {
        var rig = new Rig();
        var task = rig.Handler.DropAsync(Model(), null);
        Assert.Equal(ModelGuid, rig.Channel.LastSent<QueryNodeTree>().Guid);
        rig.Answer(new JsonArray(Node("barrel", -1, 0, new Vector3(2, 3, 4)), Node("lid", 0, -1, new Vector3(0, 1, 0))));

        var root = await task;

        Assert.NotNull(root);
        Assert.Equal(2, rig.Document.EntityCount);
        Assert.Contains(root!.Value, rig.Document.Roots);
        // 位置は、モデルのルートの値のまま（原点に動かさない）。
        Assert.Equal(new Vector3(2, 3, 4), Position(rig.Document, root.Value));
        Assert.Single(rig.Document.Find(root.Value)!.Children);
        Assert.Equal(4300000, (long?)rig.Document.Find(root.Value)!.FindComponent("MeshFilter")!.Get("mesh")!["fileID"]);
        Assert.Equal(root, rig.Selection.Primary);
    }

    [Fact]
    public async Task Drop_OnAnEntity_MakesTheModelItsChild()
    {
        var rig = new Rig();
        var parent = rig.AddEntity("holder");
        var task = rig.Handler.DropAsync(Model(), parent);
        rig.Answer(new JsonArray(Node("barrel", -1, 0, Vector3.Zero)));

        var root = await task;

        Assert.Equal(parent, rig.Document.Find(root!.Value)!.Parent);
        Assert.Equal([root.Value], rig.Document.Find(parent)!.Children);
    }

    [Fact]
    public async Task Undo_RemovesTheWholeHierarchyAtOnce_AndRedoBringsItBackWithTheSameIds()
    {
        var rig = new Rig();
        var task = rig.Handler.DropAsync(Model(), null);
        rig.Answer(new JsonArray(Node("root", -1, -1, Vector3.Zero), Node("child", 0, 0, Vector3.One), Node("grandchild", 1, 0, Vector3.One)));
        var root = (await task)!.Value;
        var ids = rig.Document.Entities().Select(entity => entity.Id).ToList();
        Assert.Equal(3, ids.Count);

        rig.Stack.Undo();
        Assert.Equal(0, rig.Document.EntityCount);

        rig.Stack.Redo();
        Assert.Equal(ids, rig.Document.Entities().Select(entity => entity.Id).ToList());
        Assert.Contains(root, rig.Document.Roots);
    }

    [Fact]
    public async Task Drop_OfSeveralRoots_PutsThemUnderOneEntityAtTheOrigin_BelowTheParent()
    {
        var rig = new Rig();
        var parent = rig.AddEntity("holder");
        var task = rig.Handler.DropAsync(Model(), parent);
        rig.Answer(new JsonArray(Node("a", -1, -1, new Vector3(1, 0, 0)), Node("b", -1, -1, new Vector3(2, 0, 0))));

        var root = (await task)!.Value;

        Assert.Equal(4, rig.Document.EntityCount);
        Assert.Equal(parent, rig.Document.Find(root)!.Parent);
        Assert.Equal(Vector3.Zero, Position(rig.Document, root));
        Assert.Equal(2, rig.Document.Find(root)!.Children.Count);
    }

    [Fact]
    public void CanDrop_AcceptsOnlyModels_NotOtherKindsOrSubAssets()
    {
        var rig = new Rig();
        var parent = rig.AddEntity("holder");

        Assert.True(rig.Handler.CanDrop(Model(), null));
        Assert.True(rig.Handler.CanDrop(Model(), parent));
        Assert.False(rig.Handler.CanDrop(new AssetDragData(AssetGuid.Parse(TextureGuid), 0, AssetTypeResolver.Texture2D), null));
        Assert.False(rig.Handler.CanDrop(Model(fileId: 4300000), null));
        Assert.False(rig.Handler.CanDrop(new AssetDragData(AssetGuid.NewId(), 0, AssetTypeResolver.Model), null));
        Assert.False(rig.Handler.CanDrop(null, null));
        Assert.False(rig.Handler.CanDrop(Model(), EntityId.NewId()));
    }

    [Fact]
    public async Task Drop_OfANonModel_DoesNothing()
    {
        var rig = new Rig();

        Assert.Null(await rig.Handler.DropAsync(new AssetDragData(AssetGuid.Parse(TextureGuid), 0, AssetTypeResolver.Texture2D), null));
        Assert.Empty(rig.Channel.SentEnvelopes);
        Assert.Equal(0, rig.Document.EntityCount);
    }

    [Fact]
    public async Task WhileTheRuntimeIsStopped_DropIsDisabled_AndAskingToStartItIsShown()
    {
        var rig = new Rig { RuntimeAvailable = false };

        Assert.False(rig.Handler.CanDrop(Model(), null));
        Assert.Null(await rig.Handler.DropAsync(Model(), null));
        Assert.Equal(["ランタイムを起動してください"], rig.Notices);
        Assert.Empty(rig.Channel.SentEnvelopes);
        Assert.Equal(0, rig.Document.EntityCount);
    }

    [Fact]
    public async Task Drop_WhenTheRuntimeCannotAnswerTheNodeTree_CreatesNothingAndWarns()
    {
        var rig = new Rig();
        var task = rig.Handler.DropAsync(Model(), null);
        rig.Answer([], found: false);

        Assert.Null(await task);
        Assert.Equal(0, rig.Document.EntityCount);
        Assert.Single(rig.Warnings);
    }

    [Fact]
    public async Task Drop_WhenTheConnectionIsLostBeforeTheAnswer_CreatesNothingAndWarns()
    {
        var rig = new Rig();
        var task = rig.Handler.DropAsync(Model(), null);
        rig.Channel.RaiseDisconnected();

        Assert.Null(await task);
        Assert.Equal(0, rig.Document.EntityCount);
        Assert.Single(rig.Warnings);
    }
}

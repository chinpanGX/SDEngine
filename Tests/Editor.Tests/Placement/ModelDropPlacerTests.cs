using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Placement;

/// <summary>FR-PLC-02: モデルのドラッグ配置（エディタ主導の流れ、位置、階層、1 回の Undo、ランタイム停止中）。</summary>
public sealed class ModelDropPlacerTests
{
    private const string ModelGuid = "b4a11e10000000000000000000000001";
    private const string ModelPath = "Assets/Models/barrel.gltf";

    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    private sealed class Rig
    {
        public SceneDocument Document { get; } = new();
        public UndoStack Stack { get; } = new();
        public SelectionService Selection { get; } = new();
        public FakeRuntimeChannel Channel { get; } = new(connected: true);
        public List<string> Warnings { get; } = [];
        public bool RuntimeAvailable { get; set; } = true;
        public ModelDropPlacer Placer { get; }

        public Rig()
        {
            Placer = new ModelDropPlacer(
                Document,
                Selection,
                Stack,
                Schema,
                new RuntimeQueryService(Channel),
                guid => guid == ModelGuid ? ModelPath : null,
                _ => [new MetaSubAsset("Mesh", "barrel", 4300000), new MetaSubAsset("Material", "hexagons_medieval", 2100000)],
                () => RuntimeAvailable,
                Warnings.Add);
        }

        public void Answer(Vector3 position, JsonArray nodes, bool found = true)
        {
            foreach (var query in Channel.SentEnvelopes.Where(e => e.Kind == EnvelopeKind.Query).ToList())
            {
                if (query.Type == PickAt.MessageType)
                {
                    Respond(query, PickAtResult.MessageType, new PickAtResult { Hit = true, Position = ViewCameraState.WriteVector3(position) });
                }
                else
                {
                    Respond(
                        query,
                        QueryNodeTreeResult.MessageType,
                        new QueryNodeTreeResult
                        {
                            Found = found,
                            Error = found ? "" : "読めない",
                            Nodes = nodes,
                            Meshes = new JsonArray(new JsonObject { ["index"] = 0, ["name"] = "barrel", ["materials"] = new JsonArray(0) }),
                            Materials = new JsonArray(new JsonObject { ["index"] = 0, ["name"] = "hexagons_medieval" }),
                        });
                }
            }
        }

        private void Respond<T>(Envelope query, string type, T body)
            where T : notnull
        {
            Channel.RaiseMessage(Envelope.Create(EnvelopeKind.Response, type, body) with { Corr = query.Corr, Ok = true });
        }
    }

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

    private static DropOnView Drop(string guid = ModelGuid) => new() { ViewId = 0, Guid = guid, X = 120, Y = 80 };

    [Fact]
    public async Task Drop_PlacesTheRootOriginAtTheSurfacePosition_WithTheMeshReferences_AndOneUndoRemovesIt()
    {
        var rig = new Rig();
        var task = rig.Placer.PlaceAsync(Drop());
        // 面の位置とノード構成を、並べて問い合わせる。
        Assert.Contains(rig.Channel.SentEnvelopes, e => e.Type == PickAt.MessageType);
        Assert.Contains(rig.Channel.SentEnvelopes, e => e.Type == QueryNodeTree.MessageType);
        Assert.Equal(PickMode.Depth, rig.Channel.LastSent<PickAt>().Mode);
        Assert.Equal((120, 80), (rig.Channel.LastSent<PickAt>().X, rig.Channel.LastSent<PickAt>().Y));

        rig.Answer(new Vector3(1.5f, 0f, 2f), new JsonArray(Node("barrel", -1, 0, new Vector3(9, 9, 9))));
        var root = await task;

        Assert.NotNull(root);
        Assert.Equal(1, rig.Document.EntityCount);
        Assert.Equal(new Vector3(1.5f, 0f, 2f), Position(rig.Document, root.Value));
        var entity = rig.Document.Find(root.Value)!;
        var filter = entity.FindComponent("MeshFilter")!;
        Assert.Equal(ModelGuid, (string?)filter.Get("mesh")!["guid"]);
        Assert.Equal(4300000, (long?)filter.Get("mesh")!["fileID"]);
        var materials = (JsonArray)entity.FindComponent("MeshRenderer")!.Get("materials")!;
        Assert.Equal(2100000, (long?)materials[0]!["fileID"]);
        Assert.Equal(root, rig.Selection.Primary);

        rig.Stack.Undo();
        Assert.Equal(0, rig.Document.EntityCount);
    }

    [Fact]
    public async Task Drop_OfAHierarchy_CreatesParentsAndChildrenInOneUndo()
    {
        var rig = new Rig();
        var task = rig.Placer.PlaceAsync(Drop());
        rig.Answer(
            new Vector3(0, 1, 0),
            new JsonArray(Node("root", -1, -1, Vector3.Zero), Node("child", 0, 0, new Vector3(0, 2, 0)), Node("grandchild", 1, 0, new Vector3(1, 0, 0))));
        var root = await task;

        Assert.Equal(3, rig.Document.EntityCount);
        Assert.Equal(new Vector3(0, 1, 0), Position(rig.Document, root!.Value));
        var child = rig.Document.Find(root.Value)!.Children.Single();
        Assert.Equal(new Vector3(0, 2, 0), Position(rig.Document, child));
        Assert.Single(rig.Document.Find(child)!.Children);

        rig.Stack.Undo();
        Assert.Equal(0, rig.Document.EntityCount);
        rig.Stack.Redo();
        Assert.Equal(3, rig.Document.EntityCount);
    }

    [Fact]
    public async Task Drop_OfSeveralRoots_PutsThemUnderOneEntityAtThePosition()
    {
        var rig = new Rig();
        var task = rig.Placer.PlaceAsync(Drop());
        rig.Answer(new Vector3(4, 0, 4), new JsonArray(Node("a", -1, -1, new Vector3(1, 0, 0)), Node("b", -1, -1, new Vector3(2, 0, 0))));
        var root = await task;

        Assert.Equal(3, rig.Document.EntityCount);
        Assert.Equal(new Vector3(4, 0, 4), Position(rig.Document, root!.Value));
        Assert.Equal(2, rig.Document.Find(root.Value)!.Children.Count);
    }

    [Fact]
    public async Task Drop_WhileTheRuntimeIsStopped_DoesNothingAndSendsNoQuery()
    {
        var rig = new Rig { RuntimeAvailable = false };

        var root = await rig.Placer.PlaceAsync(Drop());

        Assert.Null(root);
        Assert.Empty(rig.Channel.SentEnvelopes);
        Assert.Equal(0, rig.Document.EntityCount);
    }

    [Fact]
    public async Task Drop_OfANonModel_IsIgnored()
    {
        var rig = new Rig();

        Assert.Null(await rig.Placer.PlaceAsync(Drop("00000000000000000000000000000009")));
        Assert.Empty(rig.Channel.SentEnvelopes);
    }

    [Fact]
    public async Task Drop_WhenTheRuntimeCannotAnswerTheNodeTree_PlacesNothingAndWarns()
    {
        var rig = new Rig();
        var task = rig.Placer.PlaceAsync(Drop());
        rig.Answer(Vector3.Zero, [], found: false);

        Assert.Null(await task);
        Assert.Equal(0, rig.Document.EntityCount);
        Assert.Single(rig.Warnings);
    }

    [Fact]
    public async Task Drop_WhenTheConnectionIsLostBeforeTheAnswer_CancelsThePlacement()
    {
        var rig = new Rig();
        var task = rig.Placer.PlaceAsync(Drop());
        rig.Channel.RaiseDisconnected();

        Assert.Null(await task);
        Assert.Equal(0, rig.Document.EntityCount);
        Assert.Single(rig.Warnings);
    }

    [Fact]
    public async Task Drop_WhenTheDepthReadbackFails_DoesNotPlaceAtTheOrigin_AndWarns()
    {
        var rig = new Rig();
        var task = rig.Placer.PlaceAsync(Drop());
        var pick = rig.Channel.SentEnvelopes.First(e => e.Type == PickAt.MessageType);
        rig.Channel.RaiseMessage(
            Envelope.Create(EnvelopeKind.Response, PickAtResult.MessageType, new PickAtResult())
                with { Corr = pick.Corr, Ok = false, Error = new JsonObject { ["message"] = "深度を読み戻せなかった" } });
        rig.Answer(Vector3.One, new JsonArray(Node("barrel", -1, 0, Vector3.Zero)));

        Assert.Null(await task);
        Assert.Equal(0, rig.Document.EntityCount);
        Assert.Single(rig.Warnings);
    }
}

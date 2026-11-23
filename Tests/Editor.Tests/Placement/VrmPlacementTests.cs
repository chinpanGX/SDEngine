using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Placement;

/// <summary>FR-TOON-05: skin を持つモデル（VRM）の配置。SkinnedMeshRenderer、ボーンの参照、VrmNodeReference、1 回の Undo。</summary>
public sealed class VrmPlacementTests
{
    private const string ModelGuid = "b4a11e10000000000000000000000002";
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    private static JsonObject Node(string name, int parent, int mesh, int skin) => new()
    {
        ["index"] = 0,
        ["name"] = name,
        ["parent"] = parent,
        ["mesh"] = mesh,
        ["skin"] = skin,
        ["translation"] = ViewCameraState.WriteVector3(Vector3.Zero),
        ["rotation"] = ViewCameraState.WriteQuaternion(Quaternion.Identity),
        ["scale"] = ViewCameraState.WriteVector3(Vector3.One),
    };

    [Fact]
    public void Create_SkinnedNode_GetsSkinnedMeshRendererWithBones_AndEveryNodeGetsNodeReference_AndOneUndoRemovesAll()
    {
        var document = new SceneDocument();
        var undo = new UndoStack();
        var builder = new ModelEntityBuilder(
            document, new SelectionService(), undo, Schema,
            _ => [new MetaSubAsset("Mesh", "body", 4300000), new MetaSubAsset("Material", "skin", 2100000)],
            _ => { });
        var tree = new QueryNodeTreeResult
        {
            Found = true,
            Nodes = new JsonArray(Node("root", -1, -1, -1), Node("hips", 0, -1, -1), Node("body", 0, 0, 0)),
            Meshes = new JsonArray(new JsonObject { ["index"] = 0, ["name"] = "body", ["materials"] = new JsonArray(0) }),
            Materials = new JsonArray(new JsonObject { ["index"] = 0, ["name"] = "skin" }),
            Skins = new JsonArray(new JsonObject { ["joints"] = new JsonArray(1, 0) }),
        };

        var root = builder.Create(ModelGuid, "Assets/Models/avatar.vrm", tree, null, null);

        Assert.NotNull(root);
        Assert.Equal(3, document.EntityCount);
        var body = document.Entities().Single(e => new EntityInfoView(e.FindComponent(EntityInfoView.TypeName)!).Name == "body");
        Assert.Null(body.FindComponent("MeshFilter"));
        var skinned = body.FindComponent("SkinnedMeshRenderer")!;
        var bones = (JsonArray)skinned.Get("bones")!;
        Assert.Equal(2, bones.Count);
        var hips = document.Entities().Single(e => new EntityInfoView(e.FindComponent(EntityInfoView.TypeName)!).Name == "hips");
        Assert.Equal(hips.Id.ToString(), (string?)bones[0]!["entity"]);
        Assert.Equal(root.Value.ToString(), (string?)bones[1]!["entity"]);
        Assert.Equal(2, (int?)body.FindComponent("VrmNodeReference")!.Get("nodeIndex"));
        Assert.All(document.Entities(), e => Assert.NotNull(e.FindComponent("VrmNodeReference")));

        undo.Undo();
        Assert.Equal(0, document.EntityCount);
    }
}

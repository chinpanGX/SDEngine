using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using Xunit;

namespace SDEngine.Editor.Tests;

// 並びのフィールドと LayerMask の YAML（FR-INS-05）。C++ の ComponentYaml と同じ形で書く（ListFieldTests.cpp）。
public class SceneYamlListTests
{
    private const string Guid2 = "22222222222222222222222222222222";
    private const string Guid3 = "33333333333333333333333333333333";

    private static SceneDocument SceneWith(params string[] typeNames)
    {
        var schema = SampleScenes.LoadSchema();
        var scene = new SceneDocument();
        List<ComponentData> components =
        [
            SampleScenes.Info(schema, "Root"),
            SampleScenes.Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1]),
            .. typeNames.Select(name => ComponentData.CreateDefault(schema, name)),
        ];
        scene.CreateEntity(SampleScenes.RootId, null, 0, components);
        return scene;
    }

    [Fact]
    public void A_list_of_references_is_written_as_a_block_sequence_and_read_back()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = SceneWith("MeshRenderer");
        scene.SetFields(SampleScenes.RootId, "MeshRenderer", [("materials", new JsonArray(
            new JsonObject { ["guid"] = Guid2, ["fileID"] = 2100000 },
            new JsonObject { ["guid"] = Guid3, ["fileID"] = 2100000 }))]);

        var yaml = SceneYaml.Write(scene, schema);

        Assert.Contains(
            "MeshRenderer:\n  serializedVersion: 1\n  m_GameObject: {fileID: " + SampleScenes.RootId.LowBits() + "}\n"
            + "  m_Enabled: 1\n  m_Materials:\n"
            + "  - {fileID: 2100000, guid: " + Guid2 + ", type: 2}\n"
            + "  - {fileID: 2100000, guid: " + Guid3 + ", type: 2}\n",
            yaml);

        var read = SceneYaml.Read(yaml, schema).Single();
        var materials = read.FindComponent("MeshRenderer")!.Get("materials")!.AsArray();
        Assert.Equal(2, materials.Count);
        Assert.Equal(Guid2, materials[0]!["guid"]!.GetValue<string>());
        Assert.Equal(2100000L, materials[1]!["fileID"]!.GetValue<long>());
        Assert.Equal(yaml, SceneYaml.Write(RebuiltScene(read), schema));
    }

    [Fact]
    public void An_empty_list_is_written_as_brackets_and_an_unset_reference_as_fileID_0()
    {
        var schema = SampleScenes.LoadSchema();
        var yaml = SceneYaml.Write(SceneWith("MeshRenderer", "MeshFilter"), schema);

        Assert.Contains("  m_Enabled: 1\n  m_Materials: []\n", yaml);
        Assert.Contains("  m_Mesh: {fileID: 0}\n", yaml);

        var read = SceneYaml.Read(yaml, schema).Single();
        Assert.Empty(read.FindComponent("MeshRenderer")!.Get("materials")!.AsArray());
        Assert.Null(read.FindComponent("MeshFilter")!.Get("mesh"));
    }

    [Fact]
    public void Components_are_written_in_type_name_order_with_unity_class_ids()
    {
        var schema = SampleScenes.LoadSchema();
        var yaml = SceneYaml.Write(SceneWith("MeshRenderer", "Light", "Camera", "MeshFilter"), schema);

        var headers = yaml.Split('\n').Where(line => line.StartsWith("--- !u!", StringComparison.Ordinal)).Select(line => line.Split(' ')[1]).ToList();
        Assert.Equal(["!u!1", "!u!4", "!u!20", "!u!108", "!u!33", "!u!23"], headers);
        Assert.Contains("\nCamera:\n", yaml);
        Assert.Contains("\nLight:\n", yaml);
        Assert.Contains("\nMeshFilter:\n", yaml);
        Assert.Contains("\nMeshRenderer:\n", yaml);
    }

    [Fact]
    public void A_layerMask_is_written_as_an_unsigned_integer_and_read_back()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = SceneWith("Camera");
        Assert.Contains("  m_VolumeMask: 4294967295\n", SceneYaml.Write(scene, schema));

        scene.SetFields(SampleScenes.RootId, "Camera", [("volumeMask", JsonValue.Create(33L))]);
        var yaml = SceneYaml.Write(scene, schema);
        Assert.Contains("  m_VolumeMask: 33\n", yaml);
        var read = SceneYaml.Read(yaml, schema).Single();
        Assert.Equal(33L, read.FindComponent("Camera")!.Get("volumeMask")!.GetValue<long>());
    }

    [Theory]
    [InlineData("-1")]
    [InlineData("4294967296")]
    [InlineData("abc")]
    public void A_layerMask_outside_32_bits_is_refused(string text)
    {
        var schema = SampleScenes.LoadSchema();
        var yaml = SceneYaml.Write(SceneWith("Camera"), schema).Replace("  m_VolumeMask: 4294967295\n", $"  m_VolumeMask: {text}\n");

        Assert.Throws<SceneYamlException>(() => SceneYaml.Read(yaml, schema));
    }

    [Fact]
    public void A_list_that_is_not_a_sequence_is_refused()
    {
        var schema = SampleScenes.LoadSchema();
        var yaml = SceneYaml.Write(SceneWith("MeshRenderer"), schema).Replace("  m_Materials: []\n", "  m_Materials: 5\n");

        Assert.Throws<SceneYamlException>(() => SceneYaml.Read(yaml, schema));
    }

    private static SceneDocument RebuiltScene(EntityData entity)
    {
        var scene = new SceneDocument();
        scene.ReplaceAll([entity]);
        return scene;
    }
}

using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using Xunit;

namespace SDEngine.Editor.Tests;

public class SceneYamlTests
{
    private readonly SchemaDocument _schema = SampleScenes.LoadSchema();

    private string WriteSample()
    {
        return SceneYaml.Write(SampleScenes.ThreeLevelHierarchy(_schema), _schema);
    }

    // 受け入れ条件 1 の前半: C# のデータをファイルに保存する
    [Fact]
    public void SampleScene_IsWrittenToTheCommittedSceneFile()
    {
        var yaml = SceneYaml.Write(SampleScenes.ThreeLevelHierarchy(_schema), _schema);

        Assert.Equal(RepoFile.Read("Tests/Scenes/ecs06_three_levels.scene"), yaml);
    }

    // C++ の SceneLoaderTests が、同じファイルを読んで書き直して同じになることを確かめる
    [Fact]
    public void ComponentsOtherThanTransform_AreWrittenInTypeNameOrder_LikeTheRuntime()
    {
        var yaml = SceneYaml.Write(SampleScenes.ReversedComponentOrder(_schema), _schema);

        Assert.Equal(RepoFile.Read("Tests/Scenes/ecs06_component_order.scene"), yaml);
        Assert.True(yaml.IndexOf("m_TypeName: \"TestFragile\"", StringComparison.Ordinal)
            < yaml.IndexOf("m_TypeName: \"TestLamp\"", StringComparison.Ordinal));
    }

    [Fact]
    public void FileIds_AreTheGuidLow64BitsAndTheHashOfGuidAndTypeName()
    {
        var yaml = WriteSample();

        Assert.Equal(yaml, WriteSample());
        Assert.Equal(0x0123456789abcdefL, SampleScenes.RootId.LowBits());
        Assert.Equal(unchecked((long)0xbbbbbbbbbbbbbbbbUL), SampleScenes.GrandchildId.LowBits());
        Assert.Contains("--- !u!1 &81985529216486895\n", yaml);
        Assert.Contains("--- !u!1 &-4919131752989213765\n", yaml);

        // hash64 の入力は、GUID の 16 バイト（表記の順）に型名の UTF-8 をつないだもの。
        var input = Convert.FromHexString("0123456789abcdef0123456789abcdef").Concat("Transform"u8.ToArray()).ToArray();
        var transformId = unchecked((long)Hash64.Compute(input));
        Assert.Equal(transformId, SceneYaml.ComponentFileId(SampleScenes.RootId, "Transform"));
        Assert.Contains($"--- !u!4 &{transformId}\n", yaml);
    }

    [Fact]
    public void WrittenScene_ReadsBackToTheSameEntitiesAndValues()
    {
        var entities = SceneYaml.Read(WriteSample(), _schema);

        Assert.Equal([SampleScenes.RootId, SampleScenes.ChildId, SampleScenes.GrandchildId], entities.Select(entity => entity.Id));
        Assert.Equal([null, SampleScenes.RootId, SampleScenes.ChildId], entities.Select(entity => entity.Parent));
        var grandchild = new EntityInfoView(entities[2].FindComponent("EntityInfo")!);
        Assert.Equal("Grandchild", grandchild.Name);
        Assert.False(grandchild.IsActive);
        Assert.Equal(5, grandchild.Layer);
        Assert.Equal("Player", grandchild.Tag);
        Assert.False(grandchild.IsStatic);
        Assert.True(new EntityInfoView(entities[0].FindComponent("EntityInfo")!).IsStatic);
        Assert.Equal(new System.Numerics.Vector3(0.5f, 0, -1.25f), new TransformView(entities[1].FindComponent("Transform")!).LocalPosition);
        var lamp = entities[1].FindComponent("TestLamp")!;
        Assert.Equal("On", lamp.Get("mode")!.GetValue<string>());
        Assert.Empty(lamp.Validate(_schema));

        var scene = new SceneDocument();
        scene.ReplaceAll(entities);
        Assert.Equal(WriteSample(), SceneYaml.Write(scene, _schema));
    }

    [Fact]
    public void UnknownComponent_IsKeptAndWrittenBack()
    {
        var unknown = $$"""
            --- !u!23 &99
            MeshRenderer:
              serializedVersion: 2
              m_GameObject: {fileID: {{SampleScenes.RootId.LowBits()}}}
              m_CastShadows: 1
              m_Materials:
              - {fileID: 2100000, guid: abcdefabcdefabcdefabcdefabcdefab, type: 2}

            """;

        var entities = SceneYaml.Read(WriteSample() + unknown, _schema);
        var scene = new SceneDocument();
        scene.ReplaceAll(entities);
        var written = SceneYaml.Write(scene, _schema);

        Assert.Contains("--- !u!23 &", written);
        Assert.Contains(
            $"MeshRenderer:\n  serializedVersion: 2\n  m_GameObject: {{fileID: {SampleScenes.RootId.LowBits()}}}\n  m_CastShadows: 1\n  m_Materials:\n"
            + "  - {fileID: 2100000, guid: abcdefabcdefabcdefabcdefabcdefab, type: 2}\n", written);
    }

    [Fact]
    public void FieldRemovedFromTheSchema_IsKeptAndWrittenBack()
    {
        var yaml = WriteSample().Replace("  m_SpotAngle: 45\n", "  m_SpotAngle: 45\n  m_OldField: 7\n");

        var scene = new SceneDocument();
        scene.ReplaceAll(SceneYaml.Read(yaml, _schema));

        Assert.Contains("  m_SpotAngle: 45\n  m_OldField: 7\n", SceneYaml.Write(scene, _schema));
    }

    [Fact]
    public void ASerializedVersionOtherThanTheCurrentOne_IsAnErrorWithTheLine()
    {
        var yaml = WriteSample();
        var at = yaml.IndexOf("Transform:\n  serializedVersion: 1", StringComparison.Ordinal);
        var old = yaml.Remove(at, "Transform:\n  serializedVersion: 1".Length).Insert(at, "Transform:\n  serializedVersion: 0");

        var exception = Assert.Throws<SceneYamlException>(() => SceneYaml.Read(old, _schema));

        Assert.True(exception.Line > 0);
        Assert.Contains("serializedVersion", exception.Message);
    }

    [Fact]
    public void BrokenFiles_AreSceneYamlExceptions()
    {
        Assert.Throws<SceneYamlException>(() => SceneYaml.Read("not a scene\n", _schema));
        Assert.Throws<SceneYamlException>(() => SceneYaml.Read("--- !u!1\nGameObject:\n  m_Name: x\n", _schema));
        Assert.Throws<SceneYamlException>(() => SceneYaml.Read("%YAML 1.1\n--- !u!1 &1\nGameObject:\n  serializedVersion: 1\n  m_EntityGuid: nope\n", _schema));
    }

    [Theory]
    [InlineData(0f, "0")]
    [InlineData(1f, "1")]
    [InlineData(-2.5f, "-2.5")]
    [InlineData(0.1f, "0.1")]
    [InlineData(100f, "100")]
    [InlineData(1e8f, "1e+08")]
    [InlineData(0.001f, "0.001")]
    [InlineData(0.0001f, "1e-04")]
    [InlineData(0.70710677f, "0.70710677")]
    public void Floats_AreTheShortestTextThatReadsBack_LikeToChars(float value, string expected)
    {
        Assert.Equal(expected, FloatText.Shortest(value));
        Assert.Equal(value, float.Parse(expected, System.Globalization.CultureInfo.InvariantCulture));
    }

    [Fact]
    public void ComponentData_IsFilledWithSchemaDefaults_AndRejectsUnknownFieldTypes()
    {
        var lamp = ComponentData.CreateDefault(_schema, "TestLamp");

        Assert.Equal("On", lamp.Get("mode")!.GetValue<string>());
        Assert.Equal(3, lamp.Get("count")!.GetValue<int>());
        Assert.Empty(lamp.Validate(_schema));

        lamp.Set("count", JsonValue.Create("three"));
        lamp.Set("mode", JsonValue.Create("Sideways"));
        lamp.Set("nothing", JsonValue.Create(1));
        var problems = lamp.Validate(_schema);
        Assert.Equal(3, problems.Count);
        Assert.Contains(problems, problem => problem.StartsWith("TestLamp.count", StringComparison.Ordinal));
        Assert.Contains(problems, problem => problem.StartsWith("TestLamp.mode", StringComparison.Ordinal));
        Assert.Contains(problems, problem => problem.StartsWith("TestLamp.nothing", StringComparison.Ordinal));
        Assert.Single(new ComponentData("Missing").Validate(_schema));
        Assert.Throws<KeyNotFoundException>(() => ComponentData.CreateDefault(_schema, "Missing"));
    }

    [Fact]
    public void Views_ReadAndWriteTheComponentData()
    {
        var transform = new TransformView(ComponentData.CreateDefault(_schema, "Transform"));
        Assert.Equal(System.Numerics.Quaternion.Identity, transform.LocalRotation);
        transform.LocalPosition = new System.Numerics.Vector3(1, 2, 3);
        Assert.Equal(new System.Numerics.Vector3(1, 2, 3), transform.LocalPosition);

        var info = new EntityInfoView(ComponentData.CreateDefault(_schema, "EntityInfo"));
        Assert.True(info.IsActive);
        Assert.False(info.IsStatic);
        info.Name = "Lamp";
        info.Layer = 3;
        Assert.Equal("Lamp", info.Name);
        Assert.Equal(3, info.Layer);

        Assert.Throws<ArgumentException>(() => new TransformView(new ComponentData("EntityInfo")));
    }

    [Fact]
    public void EntityId_IsLowerHexWithoutHyphens()
    {
        var id = EntityId.NewId();

        Assert.Equal(32, id.ToString().Length);
        Assert.Equal(id, EntityId.Parse(id.ToString()));
        Assert.False(EntityId.TryParse("0123456789ABCDEF0123456789ABCDEF", out _));
        Assert.False(EntityId.TryParse("01234567-89ab-cdef-0123-456789abcdef", out _));
        Assert.Equal(Convert.FromHexString("0123456789abcdef0123456789abcdef"), SampleScenes.RootId.ToBytes());
    }
}

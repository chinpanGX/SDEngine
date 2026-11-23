using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Sync;

// 受け入れ条件 1: C# の送信（FR-EDT-03）。見本は C++ の SceneCommandApplierTests と同じファイル（Tests/Data/Protocol/messages/。D-TST-09）。
public sealed class EditCommandBuilderTests : IDisposable
{
    private static readonly EntityId Root = EntityId.Parse("000000000000000000000000000000a1");
    private static readonly EntityId Child = EntityId.Parse("000000000000000000000000000000b2");

    private readonly SceneDocument _scene = new();
    private readonly FakeRuntimeChannel _channel = new(connected: true);
    private readonly EditCommandBuilder _builder;

    public EditCommandBuilderTests()
    {
        _builder = new EditCommandBuilder(_scene, _channel);
    }

    public void Dispose()
    {
        _builder.Dispose();
    }

    private static ComponentData Transform(double x = 0, double y = 0, double z = 0)
    {
        var component = new ComponentData("Transform");
        component.Set("localPosition", new JsonArray(x, y, z));
        component.Set("localRotation", new JsonArray(0, 0, 0, 1));
        component.Set("localScale", new JsonArray(1, 1, 1));
        return component;
    }

    private static ComponentData Info(string name)
    {
        var component = new ComponentData("EntityInfo");
        component.Set("name", name);
        component.Set("isActive", true);
        component.Set("tagString", "Untagged");
        component.Set("layer", 0);
        component.Set("staticEditorFlags", false);
        return component;
    }

    /// <summary>送ったメッセージの本文が、共有の見本の本文と同じか（epoch と seq は FR-EDT-14 の SyncSession が付ける）。</summary>
    private static void AssertMatchesSample(Envelope sent, string sampleName)
    {
        var sample = Envelope.Parse(RepoFile.ReadTestData(Path.Combine("messages", sampleName + ".json")));
        Assert.Equal(sample.Type, sent.Type);
        Assert.Equal(sample.Kind, sent.Kind);
        // 値は、JSON の文字列にして読み直してから比べる（数の型の違いを吸収するため）。
        var written = JsonNode.Parse(sent.ToJson())!["body"];
        Assert.True(JsonNode.DeepEquals(JsonNode.Parse(sample.ToJson())!["body"], written),
            $"{sampleName}: {written?.ToJsonString()}");
    }

    private Envelope OnlySent()
    {
        return Assert.Single(_channel.SentEnvelopes);
    }

    [Fact]
    public void MovingAnEntity_ProducesOneSetFieldsWithAllChangedTransformFields()
    {
        _scene.CreateEntity(Root, null, 0, [Info("Root"), Transform()]);
        var before = _channel.SentEnvelopes.Count;

        _scene.SetFields(Root, "Transform",
        [
            ("localPosition", new JsonArray(1, 2, 3)),
            ("localRotation", new JsonArray(0, 1, 0, 0)),
        ]);

        Assert.Equal(before + 1, _channel.SentEnvelopes.Count);
        var message = _channel.LastSent<SetFields>();
        Assert.Equal(Root.ToString(), message.Guid);
        Assert.Equal("Transform", message.Component);
        var fields = Assert.IsType<JsonObject>(message.Fields);
        Assert.Equal(2, fields.Count);
        Assert.Equal("[1,2,3]", fields["localPosition"]!.ToJsonString());
        Assert.Equal("[0,1,0,0]", fields["localRotation"]!.ToJsonString());
    }

    [Fact]
    public void ChangingOneField_ProducesTheSampleSetFields()
    {
        _scene.CreateEntity(Child, null, 0, [Info("Child"), Transform()]);

        _scene.SetFields(Child, "Transform", [("localPosition", new JsonArray(1, 2, 3))]);

        AssertMatchesSample(_channel.SentEnvelopes[^1], "SetFields_transform_localPosition");
    }

    [Fact]
    public void ChangingANestedPath_SendsThePathWithItsValue()
    {
        _scene.CreateEntity(Child, null, 0, [Info("Child"), Transform()]);

        _scene.SetFields(Child, "Transform", [("localPosition.1", JsonValue.Create(5))]);

        var fields = Assert.IsType<JsonObject>(_channel.LastSent<SetFields>().Fields);
        Assert.Equal("5", fields["localPosition.1"]!.ToJsonString());
    }

    [Fact]
    public void CreatingARootEntity_ProducesTheSampleCreateEntity()
    {
        _scene.CreateEntity(Root, null, 0, [Info("Root"), Transform()]);

        AssertMatchesSample(OnlySent(), "CreateEntity_root");
    }

    [Fact]
    public void CreatingAChild_ProducesCreateEntityWithParentAndIndex()
    {
        _scene.CreateEntity(Root, null, 0, [Info("Root"), Transform()]);

        _scene.CreateEntity(Child, Root, 0, [Info("Child"), Transform()]);

        AssertMatchesSample(_channel.SentEnvelopes[^1], "CreateEntity_child");
    }

    [Fact]
    public void ReparentingToTheRoot_ProducesTheSampleReparent()
    {
        _scene.CreateEntity(Root, null, 0, []);
        _scene.CreateEntity(Child, Root, 0, []);

        _scene.Reparent(Child, null, 0);

        AssertMatchesSample(_channel.SentEnvelopes[^1], "Reparent");
    }

    [Fact]
    public void AddingAndRemovingAComponent_ProduceTheSampleCommands()
    {
        _scene.CreateEntity(Child, null, 0, []);

        _scene.AddComponent(Child, Transform(0, 1, 0));
        AssertMatchesSample(_channel.SentEnvelopes[^1], "AddComponent");

        _scene.RemoveComponent(Child, "Transform");
        AssertMatchesSample(_channel.SentEnvelopes[^1], "RemoveComponent");
    }

    [Fact]
    public void DestroyingAnEntityWithDescendants_ProducesOneDestroyEntityForTheTop()
    {
        _scene.CreateEntity(Root, null, 0, []);
        _scene.CreateEntity(Child, Root, 0, []);

        _scene.DestroyEntity(Root);

        AssertMatchesSample(_channel.SentEnvelopes[^1], "DestroyEntity_root");
        Assert.Equal(3, _channel.SentEnvelopes.Count);
    }

    [Fact]
    public void SeveralChangesInOneNotification_AreSentAsOneBatch()
    {
        _scene.CreateEntity(Root, null, 0, [Info("Root"), Transform()]);
        var changes = new List<SceneChange>
        {
            new EntityCreated(Child, Root, 0),
            new FieldsChanged(Root, "Transform", ["localPosition"]),
        };
        _scene.CreateEntity(Child, Root, 0, [Info("Child"), Transform()]);

        var envelope = EditCommandBuilder.Build(_scene, changes);

        Assert.NotNull(envelope);
        Assert.Equal(Batch.MessageType, envelope.Type);
        var batch = envelope.ReadBody<Batch>();
        Assert.Equal([CreateEntity.MessageType, SetFields.MessageType], batch.Commands.Select(item => item.Type));
    }

    [Fact]
    public void ABatchOfCreatesReparentAndEdit_MatchesTheSampleBatch()
    {
        _scene.CreateEntity(Root, null, 0, [Info("Root"), Transform()]);
        _scene.CreateEntity(Child, null, 1, [Info("Child"), Transform(4, 5, 6)]);
        _scene.Reparent(Child, Root, 0);
        var changes = new List<SceneChange>
        {
            new EntityCreated(Root, null, 0),
            new EntityCreated(Child, null, 1),
            new EntityReparented(Child, null, Root, 0),
            new FieldsChanged(Child, "Transform", ["localPosition"]),
        };

        var envelope = EditCommandBuilder.Build(_scene, changes);

        Assert.NotNull(envelope);
        AssertMatchesSample(envelope, "Batch");
    }

    [Fact]
    public void DocumentReplaced_SendsNothing()
    {
        _scene.ReplaceAll([]);

        Assert.Empty(_channel.SentEnvelopes);
    }

    [Fact]
    public void WhileTheRuntimeIsNotConnected_NothingIsSent()
    {
        var stopped = new FakeRuntimeChannel(connected: false);
        using var builder = new EditCommandBuilder(_scene, stopped);

        _scene.CreateEntity(Root, null, 0, []);

        Assert.Empty(stopped.SentEnvelopes);
    }

    [Fact]
    public void AfterDispose_NothingIsSent()
    {
        _builder.Dispose();

        _scene.CreateEntity(Root, null, 0, []);

        Assert.Empty(_channel.SentEnvelopes);
    }
}

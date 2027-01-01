using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>届いた値の知らせ方と、成分だけの書き込み。</summary>
public sealed partial class PlayEntityInspectorTests
{
    private static Func<int> CountChanges(INotifyPropertyChanged source, string property)
    {
        var count = 0;
        source.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == property)
            {
                ++count;
            }
        };
        return () => count;
    }

    private static JsonObject FieldsOf(Envelope sent)
    {
        return (JsonObject)sent.Body!["fields"]!;
    }

    [Fact]
    public void MovingEntity_NotifiesOnlyTheChangedFields()
    {
        var rig = new Rig();
        rig.Edited.AddComponent(rig.Cube, ComponentData.CreateDefault(Schema.Value, "Text"));
        rig.StartPlaying();
        rig.Select(rig.Cube);
        rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, ("Text", Component("Text"))));
        var position = rig.Inspector.Transform!.Position;
        var x = CountChanges(position.X, "Value");
        var y = CountChanges(position.Y, "Value");
        var name = CountChanges(rig.Inspector.Header!, "Name");
        var text = CountChanges(rig.Field<StringFieldViewModel>("Text", "text"), "Value");

        rig.Entities.Apply(Values(rig.Cube, "Cube", 1f, ("Text", Component("Text"))));
        rig.Entities.Apply(Values(rig.Cube, "Cube", 2f, ("Text", Component("Text"))));

        Assert.Equal(2, x());
        Assert.Equal(2f, position.X.Value);
        Assert.Equal(0, y());
        Assert.Equal(0, name());
        Assert.Equal(0, text());
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void ArrivedValues_KeepTheTypedText(bool isSpawned)
    {
        var rig = new Rig();
        rig.StartPlaying();
        var id = isSpawned ? rig.Spawned : rig.Cube;
        rig.Select(id);
        rig.Entities.Apply(Values(id, "Name", 1f));
        var position = rig.Inspector.Transform!.Position;
        var x = CountChanges(position.X, "Value");
        var y = CountChanges(position.Y, "Value");
        position.X.IsTyping = true;
        var values = Values(id, "Name", 5f);
        values.Components!["Transform"]!["localPosition"] = new JsonArray(5, 6, 0);

        rig.Entities.Apply(values);

        Assert.Equal(0, x());
        Assert.True(y() > 0);
        Assert.Equal(6f, position.Y.Value);
        Assert.Empty(rig.Channel.SentEnvelopes);

        position.X.Value = 78f;
        position.X.IsTyping = false;

        Assert.Single(rig.Channel.SentEnvelopes);
        Assert.True(x() > 0);
        Assert.Equal(78f, position.X.Value);
        Assert.Equal(6f, position.Y.Value);
    }

    [Fact]
    public void TypedNameAndText_AreNotNotifiedWhileTyping()
    {
        var rig = new Rig();
        rig.Edited.AddComponent(rig.Cube, ComponentData.CreateDefault(Schema.Value, "Text"));
        rig.StartPlaying();
        rig.Select(rig.Cube);
        rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, ("Text", Component("Text"))));
        var header = rig.Inspector.Header!;
        var row = rig.Field<StringFieldViewModel>("Text", "text");
        var name = CountChanges(header, "Name");
        var text = CountChanges(row, "Value");
        rig.Channel.Clear();
        header.IsTyping = true;
        row.IsTyping = true;

        rig.Entities.Apply(Values(rig.Cube, "Other", 5f, ("Text", Component("Text", ("text", JsonValue.Create("arrived"))))));

        Assert.Equal(0, name());
        Assert.Equal(0, text());

        header.IsTyping = false;
        row.IsTyping = false;

        Assert.Equal(1, name());
        Assert.Equal(1, text());
        Assert.Equal("Other", header.Name);
        Assert.Equal("arrived", row.Value);
        Assert.Empty(rig.Channel.SentEnvelopes);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void VectorAndColor_WriteOnlyTheChangedComponent(bool isSpawned)
    {
        var rig = new Rig();
        rig.Edited.AddComponent(rig.Cube, ComponentData.CreateDefault(Schema.Value, "BoxCollider"));
        rig.Edited.AddComponent(rig.Cube, ComponentData.CreateDefault(Schema.Value, "Light"));
        rig.Edited.MarkSaved();
        rig.StartPlaying("Transform", "BoxCollider", "Light");
        rig.Channel.Clear();
        var id = isSpawned ? rig.Spawned : rig.Cube;
        rig.Select(id);
        rig.Entities.Apply(Values(
            id, "Name", 1f,
            ("BoxCollider", Component("BoxCollider", ("center", new JsonArray(1, 2, 3)))),
            ("Light", Component("Light", ("color", new JsonArray(0.2f, 0.4f, 0.6f, 1f))))));
        var center = rig.Field<VectorFieldViewModel>("BoxCollider", "center");
        var color = rig.Field<ColorFieldViewModel>("Light", "color");

        // 見えている値と同じなら、書かない。
        center.Components[1].Commit(2f);
        Assert.Empty(rig.Channel.SentEnvelopes);
        Assert.Equal(0, rig.Undo.UndoCount);

        center.Components[0].Commit(9f);
        AssertOnePath("center.0", 9f);
        rig.Channel.Clear();
        color.Components[1].Commit(0.5f);
        AssertOnePath("color.1", 0.5f);

        if (isSpawned)
        {
            Assert.Equal(0, rig.Undo.UndoCount);
            Assert.False(rig.Edited.IsDirty);
            return;
        }
        var cube = rig.Edited.Find(rig.Cube)!;
        Assert.Equal([9f, 0f, 0f], JsonValues.GetFloats(cube.FindComponent("BoxCollider")!.Get("center"), new float[3]));
        Assert.Equal([1f, 0.5f, 1f, 1f], JsonValues.GetFloats(cube.FindComponent("Light")!.Get("color"), new float[4]));
        Assert.Equal(2, rig.Undo.UndoCount);
        rig.Undo.Undo();
        rig.Undo.Undo();
        Assert.Equal([0f, 0f, 0f], JsonValues.GetFloats(cube.FindComponent("BoxCollider")!.Get("center"), new float[3]));
        Assert.Equal([1f, 1f, 1f, 1f], JsonValues.GetFloats(cube.FindComponent("Light")!.Get("color"), new float[4]));

        void AssertOnePath(string path, float value)
        {
            var sent = Assert.Single(rig.Channel.SentEnvelopes);
            JsonObject fields;
            if (isSpawned)
            {
                Assert.Equal(EditPlayEntity.MessageType, sent.Type);
                fields = FieldsOf(Assert.Single(Assert.Single(rig.Channel.Sent<EditPlayEntity>()).Commands));
            }
            else
            {
                Assert.Equal(SetFields.MessageType, sent.Type);
                fields = FieldsOf(sent);
            }
            var pair = Assert.Single(fields);
            Assert.Equal(path, pair.Key);
            Assert.Equal(value, pair.Value!.GetValue<float>());
        }
    }

    [Fact]
    public void VectorAndColor_WithoutRunningValues_WriteTheWholeArray()
    {
        var rig = new Rig();
        rig.Edited.AddComponent(rig.Cube, ComponentData.CreateDefault(Schema.Value, "BoxCollider"));
        rig.Channel.Clear();
        rig.Select(rig.Cube);

        rig.Field<VectorFieldViewModel>("BoxCollider", "center").Components[0].Commit(9f);

        Assert.Equal(["center"], FieldsOf(Assert.Single(rig.Channel.SentEnvelopes)).Select(pair => pair.Key));
    }

    private static PlayValues Played(EntityId id, string field, JsonNode value)
    {
        return new PlayValues { Values = [new PlayValueEntry { Entity = id.ToString(), Component = "Volume", Field = field, Value = value }] };
    }

    [Fact]
    public void EditedVolume_FollowsTheRunningProfile()
    {
        const string Other = "Assets/Profiles/Other.volumeprofile";
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        rig.WriteFile(Other, VolumeSamples.SampleText);
        var played = new PlayValueStore();
        using var editor = new VolumeEditorViewModel(rig.VolumeData, rig.Context with { PlayValues = played });
        var id = rig.Entity.Id;

        played.Apply(Played(id, "profile", JsonValue.Create(Other)));

        Assert.Equal(Other, editor.Profile.Path);
        Assert.Same(rig.Store.Find(Other), editor.Overrides.Profile);
        Assert.Equal(VolumeFixtures.ProfilePath, rig.ProfileValue);

        // profile が同じなら、引き直さない。オーバーライドの欄で打っている文字を消さないため。
        var rows = editor.Overrides.Components;
        played.Apply(Played(id, "weight", JsonValue.Create(0.5f)));
        Assert.Same(rows, editor.Overrides.Components);

        // 同じかの判定は、見えている値と比べる。
        var running = new AssetDragData(AssetGuid.NewId(), AssetDragData.MainAssetFileId, AssetTypeResolver.VolumeProfile);
        played.Apply(Played(id, "profile", JsonValue.Create(running.Guid.ToString())));
        editor.Profile.Assign(running);
        Assert.Equal(0, rig.Undo.UndoCount);
        Assert.Equal(VolumeFixtures.ProfilePath, rig.ProfileValue);

        var stored = new AssetDragData(AssetGuid.NewId(), AssetDragData.MainAssetFileId, AssetTypeResolver.VolumeProfile);
        rig.VolumeData.Set("profile", JsonValue.Create(stored.Guid.ToString()));
        editor.Profile.Assign(stored);
        Assert.Equal(1, rig.Undo.UndoCount);
        Assert.Equal(stored.Guid.ToString(), rig.ProfileValue);

        // 止めると、データの profile に戻る。
        rig.Undo.Undo();
        played.Clear();
        Assert.Equal(stored.Guid.ToString(), editor.Profile.Path);
    }

    [Fact]
    public void EditedVolume_ShowsTheAssignedProfile()
    {
        const string PathA = "Assets/Profiles/A.volumeprofile";
        const string PathB = "Assets/Profiles/B.volumeprofile";
        using var files = new VolumeFixtures.Rig(PathA);
        files.WriteFile(PathB, VolumeSamples.SampleText);
        var database = new AssetDatabase(files.Root);
        database.Refresh();
        Assert.True(database.TryGetGuid(PathA, out var guidA));
        Assert.True(database.TryGetGuid(PathB, out var guidB));
        var store = new VolumeProfileStore(VolumeFixtures.Schema, files.Root, database: database);
        var rig = new Rig(VolumeFixtures.Schema, store);
        var volume = ComponentData.CreateDefault(VolumeFixtures.Schema, "Volume");
        volume.Set("profile", JsonValue.Create(guidA.ToString()));
        rig.Edited.AddComponent(rig.Cube, volume);
        rig.StartPlaying();
        rig.Select(rig.Cube);
        VolumeEditorViewModel Editor() =>
            Assert.IsType<VolumeEditorViewModel>(rig.Inspector.Components.Single(component => component.TypeName == "Volume").CustomEditor);

        rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, ("Volume", Component("Volume", ("profile", JsonValue.Create(guidB.ToString()))))));
        Assert.Equal(guidB.ToString(), Editor().Profile.Path);
        Assert.Same(store.Find(guidB.ToString()), Editor().Overrides.Profile);
        var undoBefore = rig.Undo.UndoCount;
        rig.Channel.Clear();

        Editor().Profile.Assign(new AssetDragData(guidA, AssetDragData.MainAssetFileId, AssetTypeResolver.VolumeProfile));

        var sent = Assert.Single(rig.Channel.SentEnvelopes);
        Assert.Equal(SetFields.MessageType, sent.Type);
        Assert.Equal(guidA.ToString(), FieldsOf(sent)["profile"]!.GetValue<string>());
        Assert.Equal(undoBefore + 1, rig.Undo.UndoCount);
        Assert.Equal(guidA.ToString(), Editor().Profile.Path);
        Assert.NotNull(Editor().Overrides.Profile);
        Assert.Same(store.Find(guidA.ToString()), Editor().Overrides.Profile);
    }
}

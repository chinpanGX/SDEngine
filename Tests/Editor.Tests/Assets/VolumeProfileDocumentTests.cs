using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// Volume Profile の保存と読み込み: 編集はメモリ上の Profile に入れ、未保存マーク（*）を付ける。編集は Undo のコマンドで行う
public sealed class VolumeProfileDocumentTests : IDisposable
{
    private readonly SchemaDocument _schema = VolumeSamples.LoadSchema();
    private readonly VolumeTempFolder _folder = new();
    private readonly UndoStack _undo = new();

    public void Dispose()
    {
        _folder.Dispose();
    }

    [Fact]
    public void ANewDocumentIsCleanAndEditsMarkItUnsaved()
    {
        var document = new VolumeProfileDocument(_schema, _folder.File("look.volumeprofile"));
        Assert.False(document.IsDirty);
        Assert.Equal("look", document.DisplayName);

        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));

        Assert.True(document.IsDirty);
        Assert.Equal("look*", document.DisplayName);
    }

    [Fact]
    public void SavingWritesTheFileAndClearsTheMark()
    {
        var document = new VolumeProfileDocument(_schema, _folder.File("look.volumeprofile"));
        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
        Assert.False(File.Exists(document.Path));

        document.Save();

        Assert.True(File.Exists(document.Path));
        Assert.False(File.Exists(document.Path + ".tmp"));
        Assert.False(document.IsDirty);
        Assert.Equal("look", document.DisplayName);
        Assert.Equal(VolumeProfileSerializer.Write(document), File.ReadAllText(document.Path!));
    }

    [Fact]
    public void SavingCreatesMissingFolders()
    {
        var document = new VolumeProfileDocument(_schema, _folder.File(Path.Combine("a", "b", "look.volumeprofile")));

        document.Save();

        Assert.True(File.Exists(document.Path));
    }

    [Fact]
    public void ADocumentWithoutAPathCannotBeSaved()
    {
        Assert.Throws<InvalidOperationException>(() => new VolumeProfileDocument(_schema).Save());
    }

    [Fact]
    public void UndoAndRedoChangeTheMemoryAndStayUnsavedAfterASave()
    {
        var document = new VolumeProfileDocument(_schema, _folder.File("look.volumeprofile"));
        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
        document.Save();

        _undo.Execute(VolumeProfileCommands.Set(document, VolumeSamples.All, "floatValue", true, JsonValue.Create(4)));
        Assert.True(document.IsDirty);
        document.Save();
        Assert.False(document.IsDirty);

        // 保存したあとの Undo は、ファイルと違う内容になるので、未保存になる
        _undo.Undo();
        Assert.True(document.IsDirty);
        var parameter = document.Find(VolumeSamples.All)!.Parameters["floatValue"];
        Assert.False(parameter.OverrideState);
        Assert.Equal(1.0, parameter.Value!.GetValue<double>());

        _undo.Redo();
        Assert.True(parameter.OverrideState);
        Assert.Equal(4.0, document.Find(VolumeSamples.All)!.Parameters["floatValue"].Value!.GetValue<double>());
    }

    [Fact]
    public void DirtyChangedIsRaisedOnlyWhenTheMarkChanges()
    {
        var document = new VolumeProfileDocument(_schema, _folder.File("look.volumeprofile"));
        var raised = 0;
        var changed = 0;
        document.DirtyChanged += (_, _) => raised++;
        document.Changed += (_, _) => changed++;

        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
        _undo.Execute(VolumeProfileCommands.SetOverride(document, VolumeSamples.All, "flag", true));
        Assert.Equal(1, raised);
        Assert.Equal(2, changed);

        document.Save();
        Assert.Equal(2, raised);
    }

    [Fact]
    public void SetOverrideKeepsTheValueAndSetValueKeepsTheOverride()
    {
        var document = new VolumeProfileDocument(_schema);
        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
        var parameter = document.Find(VolumeSamples.All)!.Parameters["clampedValue"];

        _undo.Execute(VolumeProfileCommands.SetOverride(document, VolumeSamples.All, "clampedValue", true));
        Assert.True(parameter.OverrideState);
        Assert.Equal(0.5, parameter.Value!.GetValue<double>());

        _undo.Execute(VolumeProfileCommands.SetValue(document, VolumeSamples.All, "clampedValue", JsonValue.Create(1.5)));
        Assert.True(parameter.OverrideState);
        Assert.Equal(1.5, parameter.Value!.GetValue<double>());
    }

    [Fact]
    public void ActiveCanBeToggledAndUndone()
    {
        var document = new VolumeProfileDocument(_schema);
        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.Second));

        _undo.Execute(VolumeProfileCommands.SetActive(document, VolumeSamples.Second, false));
        Assert.False(document.Find(VolumeSamples.Second)!.Active);
        _undo.Undo();
        Assert.True(document.Find(VolumeSamples.Second)!.Active);
    }

    [Fact]
    public void AnAddedOverrideHasTheSchemaDefaultsAndUndoRemovesIt()
    {
        var document = new VolumeProfileDocument(_schema);

        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));

        var all = document.Find(VolumeSamples.All)!;
        Assert.True(all.Active);
        Assert.Equal(9, all.Parameters.Count);
        Assert.All(all.Parameters.Values, parameter => Assert.False(parameter.OverrideState));
        Assert.Equal("11111111111111111111111111111111", all.Parameters["mask"].Value!["guid"]!.GetValue<string>());
        Assert.Equal(0, all.Parameters["mask"].Value!["fileID"]!.GetValue<long>());
        Assert.Empty(document.Validate());

        _undo.Undo();
        Assert.Empty(document.Components);
    }

    [Fact]
    public void AddingAnUnknownOrAnAlreadyPresentTypeIsRefusedAndNothingIsPushed()
    {
        var document = new VolumeProfileDocument(_schema);
        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
        var before = _undo.UndoCount;

        Assert.Throws<ArgumentException>(() => _undo.Execute(VolumeProfileCommands.AddComponent(document, "NoSuchOverride")));
        Assert.Throws<InvalidOperationException>(() => _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All)));

        Assert.Equal(before, _undo.UndoCount);
        Assert.Single(document.Components);
    }

    [Fact]
    public void ValuesThatDoNotMatchTheSchemaAreRefusedAndNothingChanges()
    {
        var document = new VolumeProfileDocument(_schema);
        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
        var before = _undo.UndoCount;
        var bad = new (string Field, JsonNode? Value)[]
        {
            ("floatValue", JsonValue.Create("text")),
            ("floatValue", JsonValue.Create(double.NaN)),
            ("tint", new JsonArray(1, 2, 3)),
            ("flag", JsonValue.Create(1)),
            ("quality", JsonValue.Create("Medium")),
            ("mask", JsonValue.Create(5)),
            ("mask", new JsonObject { ["guid"] = "not-a-guid", ["fileID"] = 1 }),
            ("response", new JsonObject { ["keys"] = new JsonArray(new JsonObject { ["time"] = 0 }) }),
            ("center", new JsonArray(1)),
        };

        foreach (var (field, value) in bad)
        {
            Assert.Throws<ArgumentException>(() => _undo.Execute(VolumeProfileCommands.SetValue(document, VolumeSamples.All, field, value)));
        }
        Assert.Throws<KeyNotFoundException>(() => _undo.Execute(VolumeProfileCommands.SetValue(document, VolumeSamples.All, "nothing", JsonValue.Create(1))));
        Assert.Throws<KeyNotFoundException>(() => _undo.Execute(VolumeProfileCommands.SetValue(document, VolumeSamples.Second, "strength", JsonValue.Create(1))));

        Assert.Equal(before, _undo.UndoCount);
        Assert.False(document.Find(VolumeSamples.All)!.Parameters["floatValue"].OverrideState);
        Assert.Equal(1.0, document.Find(VolumeSamples.All)!.Parameters["floatValue"].Value!.GetValue<double>());
    }

    [Fact]
    public void TheValueGivenByTheCallerIsCopied()
    {
        var document = new VolumeProfileDocument(_schema);
        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
        var tint = new JsonArray(0.5, 0.5, 0.5, 1);
        _undo.Execute(VolumeProfileCommands.SetValue(document, VolumeSamples.All, "tint", tint));

        tint[0] = 9;

        Assert.Equal(0.5, document.Find(VolumeSamples.All)!.Parameters["tint"].Value![0]!.GetValue<double>());
    }
}

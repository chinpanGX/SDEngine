using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Lighting;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-LGT-01: Lighting ウィンドウの Environment（RenderSettings）。編集、Undo、保存と読み直し、DocPatch の送信、Sun の参照切れ
public sealed class EnvironmentSettingsTests : IDisposable
{
    private const string ScenePath = "Tests/Scenes/lighting_environment.scene";
    private readonly string _dir = Path.Combine(Path.GetTempPath(), "sd-env-" + Guid.NewGuid().ToString("N"));

    public void Dispose()
    {
        if (Directory.Exists(_dir))
        {
            Directory.Delete(_dir, recursive: true);
        }
    }

    private static SceneDocument LoadSample(out SchemaDocumentHolder holder)
    {
        var schema = SampleScenes.LoadSchema();
        holder = new SchemaDocumentHolder(schema);
        var yaml = RepoFile.Read(ScenePath);
        var scene = new SceneDocument();
        scene.ReplaceAll(SceneYaml.Read(yaml, schema), SceneYaml.ReadEnvironment(yaml));
        return scene;
    }

    private sealed record SchemaDocumentHolder(SDEngine.Editor.Core.Schema.SchemaDocument Schema);

    [Fact]
    public void The_scene_file_round_trips_byte_for_byte()
    {
        var scene = LoadSample(out var holder);

        Assert.Equal(RepoFile.Read(ScenePath), SceneYaml.Write(scene, holder.Schema));
        Assert.NotEqual(0, scene.Environment.SunFileId);
    }

    [Fact]
    public void Defaults_write_no_render_settings_document()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = new SceneDocument();

        Assert.DoesNotContain("RenderSettings", SceneYaml.Write(scene, schema));
        Assert.Equal(EnvironmentSettings.Default, SceneYaml.ReadEnvironment(SceneYaml.Write(scene, schema)));
    }

    [Fact]
    public void Edit_clamps_saves_and_reloads_equal()
    {
        var scene = LoadSample(out var holder);
        var model = new LightingViewModel(scene, new UndoStack());
        var serializer = new SceneSerializer(holder.Schema);
        Directory.CreateDirectory(_dir);
        var first = Path.Combine(_dir, "first.scene");
        var second = Path.Combine(_dir, "second.scene");

        var other = model.SunOptions.First(o => o.FileId != model.SunSourceFileId).FileId;
        model.SetSunSource(other);
        model.SetEnvironmentIntensity(99f);
        model.SetReflectionIntensity(0.25f);
        Assert.Equal(8f, scene.Environment.AmbientIntensity);
        serializer.Save(scene, first);

        var loaded = new SceneDocument();
        serializer.Load(first, loaded);
        Assert.Equal(new EnvironmentSettings(other, 8f, 0.25f), loaded.Environment);
        serializer.Save(loaded, second);
        Assert.Equal(File.ReadAllBytes(first), File.ReadAllBytes(second));
    }

    [Fact]
    public void Sun_source_candidates_are_directional_lights_only()
    {
        var scene = LoadSample(out _);
        var light = scene.Entities().First(e => e.FindComponent("Light") is not null).FindComponent("Light")!;
        light.Set("type", System.Text.Json.Nodes.JsonValue.Create("Point"));

        var model = new LightingViewModel(scene, new UndoStack());

        Assert.Single(model.SunOptions);
    }

    [Fact]
    public void Undo_and_redo_restore_the_values()
    {
        var scene = new SceneDocument();
        var undo = new UndoStack();
        var model = new LightingViewModel(scene, undo);

        model.SetEnvironmentIntensity(2f);
        undo.Undo();
        Assert.Equal(1f, scene.Environment.AmbientIntensity);
        undo.Redo();
        Assert.Equal(2f, model.EnvironmentIntensity);
    }

    [Fact]
    public void Edits_send_doc_patch_with_scene_meta_guid()
    {
        Directory.CreateDirectory(_dir);
        var path = Path.Combine(_dir, "a.scene");
        File.WriteAllText(path + ".meta", "fileFormatVersion: 2\nguid: 0123456789abcdef0123456789abcdef\n");
        var scene = new SceneDocument();
        scene.SetFilePath(path);
        var channel = new FakeRuntimeChannel(connected: true);
        using var sender = new EnvironmentEditSender(scene, channel);
        var undo = new UndoStack();
        var model = new LightingViewModel(scene, undo);

        model.SetEnvironmentIntensity(3f);
        model.SetSunSource(42);
        undo.Undo();

        Assert.Equal(3, channel.SentEnvelopes.Count);
        Assert.All(channel.SentEnvelopes, e => Assert.Equal(DocPatch.MessageType, e.Type));
        Assert.Equal("0123456789abcdef0123456789abcdef", (string?)channel.SentEnvelopes[0].Body["guid"]);
        Assert.Equal("RenderSettings.m_AmbientIntensity", (string?)channel.SentEnvelopes[0].Body["path"]);
        Assert.Equal(3f, (float)channel.SentEnvelopes[0].Body["value"]!);
        Assert.Equal("RenderSettings.m_Sun", (string?)channel.SentEnvelopes[1].Body["path"]);
        Assert.Equal(0L, (long)channel.SentEnvelopes[2].Body["value"]!);
    }

    [Fact]
    public void Sun_source_shows_missing_but_keeps_the_value()
    {
        var scene = LoadSample(out _);
        var model = new LightingViewModel(scene, new UndoStack());
        var sun = scene.Environment.SunFileId;
        Assert.Equal("Sun A", model.SunSourceText);

        var target = scene.Entities().First(e => e.Id.LowBits() == sun).Id;
        scene.DestroyEntity(target);

        Assert.Equal(LightingViewModel.MissingText, model.SunSourceText);
        Assert.Equal(sun, scene.Environment.SunFileId);
    }

    [Fact]
    public void Dispose_stops_following_scene_changes()
    {
        var scene = LoadSample(out _);
        var model = new LightingViewModel(scene, new UndoStack());
        var target = scene.Entities().First(e => e.Id.LowBits() == scene.Environment.SunFileId).Id;
        model.Dispose();

        scene.DestroyEntity(target);

        Assert.Equal("Sun A", model.SunSourceText);
    }
}

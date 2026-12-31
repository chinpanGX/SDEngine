using System.Text.Json.Nodes;
using Xunit;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;

namespace SDEngine.Editor.Tests;

/// <summary>音の部品の雛形（作成メニュー、新しいシーン）と、シーンのファイルの往復。</summary>
public sealed class AudioTemplateTests
{
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    private static (CreateMenuViewModel Menu, SceneDocument Document, UndoStack Stack) Make()
    {
        var (document, _) = TestScenes.Tree("Root(A)");
        var stack = new UndoStack();
        return (new CreateMenuViewModel(document, new SelectionService(), stack, Schema), document, stack);
    }

    [Fact]
    public void CameraItem_AddsAnAudioListener_AndOneUndoRemovesIt()
    {
        var (menu, document, stack) = Make();
        var before = document.EntityCount;
        menu.Items.Single(item => item.Header == "Camera").Command!.Execute(null);
        var created = document.Find(document.Roots[^1])!;
        Assert.Single(created.Components, component => component.TypeName == "AudioListener");
        Assert.Single(created.Components, component => component.TypeName == "Camera");

        stack.Undo();
        Assert.Equal(before, document.EntityCount);
        Assert.Null(document.Find(created.Id));
    }

    [Fact]
    public void AudioSourceItem_AddsAnAudioSourceWithDefaults_AndOneUndoRemovesIt()
    {
        var (menu, document, stack) = Make();
        var before = document.EntityCount;
        var group = menu.Items.Single(item => item.Header == "Audio");
        group.Children.Single(item => item.Header == "Audio Source").Command!.Execute(null);
        var created = document.Find(document.Roots[^1])!;
        Assert.Equal("Audio Source", document.EntityInfo(created.Id).Name);
        var source = created.Components.Single(component => component.TypeName == "AudioSource");
        Assert.True(source.Get("enabled")!.GetValue<bool>());
        Assert.Null(source.Get("audioClip"));
        Assert.False(source.Get("mute")!.GetValue<bool>());
        Assert.True(source.Get("playOnAwake")!.GetValue<bool>());
        Assert.False(source.Get("loop")!.GetValue<bool>());
        Assert.Equal(128, source.Get("priority")!.GetValue<int>());
        Assert.Equal(1.0, source.Get("volume")!.GetValue<double>());
        Assert.Equal(1.0, source.Get("pitch")!.GetValue<double>());
        Assert.Equal(0.0, source.Get("stereoPan")!.GetValue<double>());
        Assert.Equal(0.0, source.Get("spatialBlend")!.GetValue<double>());
        Assert.Equal(1.0, source.Get("dopplerLevel")!.GetValue<double>());
        Assert.Equal(0.0, source.Get("spread")!.GetValue<double>());
        Assert.Equal("Logarithmic", source.Get("volumeRolloff")!.GetValue<string>());
        Assert.Equal(1.0, source.Get("minDistance")!.GetValue<double>());
        Assert.Equal(500.0, source.Get("maxDistance")!.GetValue<double>());

        stack.Undo();
        Assert.Equal(before, document.EntityCount);
        Assert.Null(document.Find(created.Id));
    }

    [Fact]
    public void NewSceneMainCamera_HasAnAudioListener()
    {
        var scene = NewAssetTemplates.Scene(Schema);
        var camera = scene.Entities().Single(entity => scene.EntityInfo(entity.Id).Name == NewAssetTemplates.MainCameraName);
        var light = scene.Entities().Single(entity => scene.EntityInfo(entity.Id).Name == NewAssetTemplates.DirectionalLightName);
        Assert.Single(camera.Components, component => component.TypeName == "AudioListener");
        Assert.DoesNotContain(light.Components, component => component.TypeName == "AudioListener");
    }

    [Fact]
    public void AudioComponents_RoundTripExactly()
    {
        var scene = new SceneDocument();
        var listener = ComponentData.CreateDefault(Schema, "AudioListener");
        listener.Set("enabled", false);
        var source = ComponentData.CreateDefault(Schema, "AudioSource");
        source.Set("enabled", false);
        source.Set("audioClip", new AssetRef("0123456789abcdef0123456789abcdef", 8300000).ToJson());
        source.Set("mute", true);
        source.Set("playOnAwake", false);
        source.Set("loop", true);
        source.Set("priority", 37);
        source.Set("volume", 0.375);
        source.Set("pitch", -1.25);
        source.Set("stereoPan", 0.625);
        source.Set("spatialBlend", 0.875);
        source.Set("dopplerLevel", 2.25);
        source.Set("spread", 112.5);
        source.Set("volumeRolloff", "Custom");
        source.Set("minDistance", 2.5);
        source.Set("maxDistance", 37.5);
        source.Set("volumeRolloffCurve", ParticleFixture.CurveOf(0.25, 0.75));
        scene.CreateEntity(EntityId.NewId(), null, int.MaxValue,
            [ComponentData.CreateDefault(Schema, EntityInfoView.TypeName), ComponentData.CreateDefault(Schema, "Transform"), listener, source]);

        var serializer = new SceneSerializer(Schema);
        var first = serializer.Serialize(scene);
        var loaded = new SceneDocument();
        loaded.ReplaceAll(serializer.Deserialize(first, out var migrated));
        Assert.False(migrated);
        var second = serializer.Serialize(loaded);

        Assert.Equal(first, second);
        // 書き落とした項目が、既定値に戻って一致したように見えないこと。
        foreach (var field in new[] { "audioClip", "mute", "playOnAwake", "loop", "priority", "volume", "pitch", "stereoPan", "spatialBlend", "dopplerLevel", "spread", "volumeRolloff", "minDistance", "maxDistance", "volumeRolloffCurve" })
        {
            var after = loaded.Entities().Single().Components.Single(component => component.TypeName == "AudioSource");
            Assert.Equal(source.Get(field)!.ToJsonString(), after.Get(field)!.ToJsonString());
        }
        Assert.False(loaded.Entities().Single().Components.Single(component => component.TypeName == "AudioListener").Get("enabled")!.GetValue<bool>());
    }
}

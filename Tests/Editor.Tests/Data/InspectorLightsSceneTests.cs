using SDEngine.Editor.Core.Data;
using Xunit;

namespace SDEngine.Editor.Tests;

// UI テスト（FR-INS-05 の Point / Spot の行）が --test-scene で読むシーンのファイル。
public class InspectorLightsSceneTests
{
    private const string Path = "Tests/Scenes/inspector_lights.scene";

    [Fact]
    public void The_scene_file_is_what_SceneYaml_writes_for_the_sample()
    {
        var schema = SampleScenes.LoadSchema();

        Assert.Equal(RepoFile.Read(Path), SceneYaml.Write(SampleScenes.InspectorLights(schema), schema));
    }

    [Fact]
    public void The_scene_file_has_a_point_light_and_a_spot_light()
    {
        var schema = SampleScenes.LoadSchema();

        var entities = SceneYaml.Read(RepoFile.Read(Path), schema);

        Assert.Equal(["Point Light", "Spot Light"], entities.Select(entity => new EntityInfoView(entity.FindComponent("EntityInfo")!).Name));
        Assert.Equal(["Point", "Spot"], entities.Select(entity => entity.FindComponent("Light")!.Get("type")!.GetValue<string>()));
        Assert.All(entities.SelectMany(entity => entity.Components), component => Assert.Empty(component.Validate(schema)));
    }
}

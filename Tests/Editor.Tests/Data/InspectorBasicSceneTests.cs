using SDEngine.Editor.Core.Data;
using Xunit;

namespace SDEngine.Editor.Tests;

// UI テスト（FR-INS-05）が --test-scene で読むシーンのファイル。C++ の SceneLoaderTests も同じファイルを読む。
public class InspectorBasicSceneTests
{
    private const string Path = "Tests/Scenes/inspector_basic.scene";

    [Fact]
    public void The_scene_file_is_what_SceneYaml_writes_for_the_sample()
    {
        var schema = SampleScenes.LoadSchema();

        Assert.Equal(RepoFile.Read(Path), SceneYaml.Write(SampleScenes.InspectorBasicWithMaterial(schema), schema));
    }

    [Fact]
    public void The_scene_file_has_the_three_entities_with_their_components()
    {
        var schema = SampleScenes.LoadSchema();

        var entities = SceneYaml.Read(RepoFile.Read(Path), schema);

        Assert.Equal(["Directional Light", "Camera", "Cube"], entities.Select(entity => new EntityInfoView(entity.FindComponent("EntityInfo")!).Name));
        Assert.Equal(["EntityInfo", "Transform", "Light"], entities[0].Components.Select(component => component.TypeName));
        Assert.Equal(["EntityInfo", "Transform", "Camera"], entities[1].Components.Select(component => component.TypeName));
        Assert.Equal(["EntityInfo", "Transform", "MeshFilter", "MeshRenderer"], entities[2].Components.Select(component => component.TypeName));
        Assert.Null(entities[2].FindComponent("MeshFilter")!.Get("mesh"));
        Assert.Equal(["5d3e0000000000000000000000000001:10303"], entities[2].FindComponent("MeshRenderer")!.Get("materials")!.AsArray().Select(material => $"{material!["guid"]}:{material["fileID"]}"));
        Assert.All(entities.SelectMany(entity => entity.Components), component => Assert.Empty(component.Validate(schema)));
    }
}

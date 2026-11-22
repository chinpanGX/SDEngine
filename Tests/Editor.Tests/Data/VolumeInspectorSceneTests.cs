using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests;

// UI テスト（FR-INS-06）が --test-scene で読むシーンと、そのシーンの Volume が指す Profile のファイル。
// Profile のパスはプロジェクトの根（Assets フォルダを持つ、リポジトリの直下）からの相対。
public class VolumeInspectorSceneTests
{
    public const string ScenePath = "Tests/Scenes/volume_inspector.scene";
    public const string ProfilePath = "Tests/Scenes/volume_inspector.volumeprofile";

    private static readonly EntityId VolumeId = EntityId.Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a104");

    /// <summary>Global Volume（Transform、Volume）1 つ。Volume の Profile は <see cref="ProfilePath"/>。</summary>
    private static SceneDocument BuildScene(SchemaDocument schema)
    {
        var scene = new SceneDocument();
        var volume = ComponentData.CreateDefault(schema, "Volume");
        volume.Set("profile", JsonValue.Create(ProfilePath));
        scene.CreateEntity(VolumeId, null, 0, [
            SampleScenes.Info(schema, "Global Volume"),
            SampleScenes.Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1]),
            volume,
        ]);
        return scene;
    }

    /// <summary>DummyOverrideA（Float の strength は override が入って 0.5、Bool の flag は override が外れて false）を 1 つ持つ Profile。</summary>
    private static VolumeProfileDocument BuildProfile(SchemaDocument schema)
    {
        var profile = new VolumeProfileDocument(schema, path: null);
        VolumeProfileCommands.AddComponent(profile, "DummyOverrideA").Do();
        VolumeProfileCommands.Set(profile, "DummyOverrideA", "strength", true, JsonValue.Create(0.5)).Do();
        return profile;
    }

    [Fact]
    public void The_scene_file_is_what_SceneYaml_writes_for_the_sample()
    {
        var schema = SampleScenes.LoadSchema();

        Assert.Equal(RepoFile.Read(ScenePath), SceneYaml.Write(BuildScene(schema), schema));
    }

    [Fact]
    public void The_profile_file_is_what_the_serializer_writes_for_the_sample()
    {
        var schema = SampleScenes.LoadSchema();

        Assert.Equal(RepoFile.Read(ProfilePath), VolumeProfileSerializer.Write(BuildProfile(schema)));
    }

    [Fact]
    public void The_scene_has_one_Global_Volume_that_points_at_the_profile_and_the_profile_has_the_dummy_override_A()
    {
        var schema = SampleScenes.LoadSchema();

        var entities = SceneYaml.Read(RepoFile.Read(ScenePath), schema);
        var profile = VolumeProfileSerializer.Read(RepoFile.Read(ProfilePath), schema);

        var entity = Assert.Single(entities);
        Assert.Equal("Global Volume", new EntityInfoView(entity.FindComponent("EntityInfo")!).Name);
        Assert.Equal(["EntityInfo", "Transform", "Volume"], entity.Components.Select(component => component.TypeName));
        Assert.Equal(ProfilePath, entity.FindComponent("Volume")!.Get("profile")!.GetValue<string>());
        Assert.Equal("Global", entity.FindComponent("Volume")!.Get("mode")!.GetValue<string>());
        var dummy = Assert.Single(profile.Components);
        Assert.Equal("DummyOverrideA", dummy.TypeName);
        Assert.True(dummy.Parameters["strength"].OverrideState);
        Assert.False(dummy.Parameters["flag"].OverrideState);
        Assert.Empty(profile.Validate());
    }
}

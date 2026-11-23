using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Settings;
using Xunit;

namespace SDEngine.Editor.Tests;

// UI テスト用の起動の引数 --test-scene と --select（FR-INS-05。D-EDT-16、D-EDT-19）。
public class TestSceneStartupTests
{
    private static readonly string ScenePath = Path.Combine(RepoFile.Root, "Tests", "Scenes", "inspector_basic.scene");

    [Fact]
    public void Without_the_arguments_nothing_is_loaded()
    {
        var options = TestSceneOptions.FromArgs(["--settings-dir", "x", "--no-spawn"]);

        Assert.Null(options.ScenePath);
        Assert.Empty(options.Select);
        Assert.False(options.IsRequested);
    }

    [Fact]
    public void The_scene_and_the_names_are_read_from_the_arguments()
    {
        var options = TestSceneOptions.FromArgs(["--test-scene", "a.scene", "--select", "Cube,Directional Light", "--no-spawn"]);

        Assert.Equal("a.scene", options.ScenePath);
        Assert.Equal(["Cube", "Directional Light"], options.Select);
        Assert.True(options.IsRequested);
    }

    [Theory]
    [InlineData("--test-scene")]
    [InlineData("--test-scene", "--no-spawn")]
    [InlineData("--test-scene", "a.scene", "--select")]
    [InlineData("--test-scene", "a.scene", "--select", "--no-spawn")]
    [InlineData("--select", "Cube")]
    public void A_missing_value_or_select_without_a_scene_is_refused(params string[] args)
    {
        Assert.Throws<ArgumentException>(() => TestSceneOptions.FromArgs(args));
    }

    [Fact]
    public void Apply_loads_the_scene_and_selects_the_named_entity()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = new SceneDocument();
        var selection = new SelectionService();

        TestSceneOptions.FromArgs(["--test-scene", ScenePath, "--select", "Cube"]).Apply(scene, selection, schema);

        Assert.Equal(["Directional Light", "Camera", "Cube"], scene.Entities().Select(entity => new EntityInfoView(entity.FindComponent("EntityInfo")!).Name));
        Assert.Equal([SampleScenes.CubeId], selection.Selected);
        Assert.Equal(SampleScenes.CubeId, selection.Primary);
    }

    [Fact]
    public void Apply_selects_several_names_with_the_first_as_primary()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = new SceneDocument();
        var selection = new SelectionService();

        TestSceneOptions.FromArgs(["--test-scene", ScenePath, "--select", "Camera,Directional Light"]).Apply(scene, selection, schema);

        Assert.Equal([SampleScenes.CameraId, SampleScenes.LightId], selection.Selected);
        Assert.Equal(SampleScenes.CameraId, selection.Primary);
    }

    [Fact]
    public void Apply_without_select_leaves_the_selection_empty()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = new SceneDocument();
        var selection = new SelectionService();

        TestSceneOptions.FromArgs(["--test-scene", ScenePath]).Apply(scene, selection, schema);

        Assert.Equal(3, scene.Entities().Count());
        Assert.Empty(selection.Selected);
    }

    [Fact]
    public void Apply_refuses_a_name_the_scene_does_not_have()
    {
        var schema = SampleScenes.LoadSchema();

        var error = Assert.Throws<InvalidOperationException>(
            () => TestSceneOptions.FromArgs(["--test-scene", ScenePath, "--select", "Nobody"]).Apply(new SceneDocument(), new SelectionService(), schema));

        Assert.Contains("Nobody", error.Message);
    }

    [Fact]
    public void Apply_refuses_a_missing_file()
    {
        var schema = SampleScenes.LoadSchema();

        Assert.Throws<FileNotFoundException>(
            () => TestSceneOptions.FromArgs(["--test-scene", Path.Combine(RepoFile.Root, "Tests", "Scenes", "nothing.scene")])
                .Apply(new SceneDocument(), new SelectionService(), schema));
    }
}

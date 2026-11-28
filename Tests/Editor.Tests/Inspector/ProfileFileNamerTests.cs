using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Volume;
using Xunit;

namespace SDEngine.Editor.Tests;

// 補助（Volume の Inspector）: New / Clone のパス（シーンが保存済み、未保存、Clone）と、プロジェクトの根の探し方。
public class ProfileFileNamerTests
{
    [Fact]
    public void New_goes_into_the_scene_name_folder_beside_the_saved_scene()
    {
        Assert.Equal(
            "Assets/Scenes/Main/Global Volume Profile.volumeprofile",
            ProfileFileNamer.NewPath("Assets/Scenes/Main.scene", "Global Volume"));
    }

    [Fact]
    public void New_cuts_an_absolute_scene_path_at_the_Assets_folder()
    {
        Assert.Equal(
            "Assets/Levels/Town/Fog Profile.volumeprofile",
            ProfileFileNamer.NewPath(@"C:\Work\Game\Assets\Levels\Town.scene", "Fog"));
    }

    [Fact]
    public void New_with_an_unsaved_scene_goes_directly_under_Assets()
    {
        Assert.Equal("Assets/Global Volume Profile.volumeprofile", ProfileFileNamer.NewPath(null, "Global Volume"));
        Assert.Equal("Assets/Global Volume Profile.volumeprofile", ProfileFileNamer.NewPath("", "Global Volume"));
    }

    [Fact]
    public void New_with_a_scene_outside_an_Assets_folder_uses_the_default_scenes_folder()
    {
        Assert.Equal("Assets/Scenes/Test/Fog Profile.volumeprofile", ProfileFileNamer.NewPath(@"C:\Elsewhere\Test.scene", "Fog"));
    }

    [Fact]
    public void New_replaces_characters_a_file_name_cannot_have_and_falls_back_for_an_empty_name()
    {
        Assert.Equal("Assets/a_b Profile.volumeprofile", ProfileFileNamer.NewPath(null, "a/b"));
        Assert.Equal("Assets/Volume Profile.volumeprofile", ProfileFileNamer.NewPath(null, "  "));
    }

    [Fact]
    public void New_numbers_the_name_while_a_file_with_the_same_name_exists()
    {
        var taken = new HashSet<string>
        {
            "Assets/Global Volume Profile.volumeprofile",
            "Assets/Global Volume Profile 1.volumeprofile",
        };

        Assert.Equal("Assets/Global Volume Profile 2.volumeprofile", ProfileFileNamer.NewPath(null, "Global Volume", taken.Contains));
    }

    [Fact]
    public void Clone_adds_1_to_the_name_in_the_same_folder()
    {
        Assert.Equal("Assets/Profiles/Sky 1.volumeprofile", ProfileFileNamer.ClonePath("Assets/Profiles/Sky.volumeprofile"));
        Assert.Equal("Assets/Profiles/Sky 1.volumeprofile", ProfileFileNamer.ClonePath(@"Assets\Profiles\Sky.volumeprofile"));
        Assert.Equal("Sky 1.volumeprofile", ProfileFileNamer.ClonePath("Sky.volumeprofile"));
    }

    [Fact]
    public void Clone_numbers_the_name_while_a_file_with_the_same_name_exists()
    {
        var taken = new HashSet<string> { "Assets/Sky 1.volumeprofile", "Assets/Sky 2.volumeprofile" };

        Assert.Equal("Assets/Sky 3.volumeprofile", ProfileFileNamer.ClonePath("Assets/Sky.volumeprofile", taken.Contains));
    }

    [Fact]
    public void The_project_root_is_the_nearest_folder_above_the_scene_that_has_an_Assets_folder()
    {
        var root = Path.Combine(Path.GetTempPath(), "sdengine-root-" + Guid.NewGuid().ToString("N"));
        try
        {
            Directory.CreateDirectory(Path.Combine(root, "Assets"));
            Directory.CreateDirectory(Path.Combine(root, "Tests", "Scenes"));

            Assert.Equal(root, VolumeProfileStore.FindProjectRoot(Path.Combine(root, "Tests", "Scenes", "x.scene")));
            Assert.Equal(Directory.GetCurrentDirectory(), VolumeProfileStore.FindProjectRoot(null));
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }
}

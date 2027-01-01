using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

public class ProjectViewModelTests
{
    private static InMemoryAssetFileSystem SampleAssets() => new(
        "Assets/Profiles/GlobalVolume.volumeprofile",
        "Assets/Profiles/Interior.volumeprofile",
        "Assets/Models/Sponza/Sponza.gltf",
        "Assets/Textures/Brick.png",
        "Assets/Models/Sponza/Sponza.gltf.meta",
        "Assets/Shaders/Common.hlsl",
        "Assets/Motions/Walk.vrma",
        "Assets/Scenes/");

    [Fact]   // 1
    public void Asset_type_comes_from_the_extension()
    {
        Assert.Equal("VolumeProfile", AssetTypeResolver.Resolve("Assets/Profiles/Interior.volumeprofile"));
        Assert.Equal("Model", AssetTypeResolver.Resolve("Assets/Models/Sponza/Sponza.gltf"));
        Assert.Equal("Texture2D", AssetTypeResolver.Resolve("Assets/Textures/Brick.png"));
        Assert.Equal("AnimationClip", AssetTypeResolver.Resolve("Assets/Motions/Walk.vrma"));
        Assert.Null(AssetTypeResolver.Resolve("Assets/Shaders/Common.hlsl"));   // 種類なし
    }

    [Fact]
    public void Remaining_extensions_of_this_requirement_and_case_are_resolved()
    {
        Assert.Equal("Model", AssetTypeResolver.Resolve("a/b.GLB"));
        Assert.Equal("Model", AssetTypeResolver.Resolve("a/b.fbx"));
        Assert.Equal("Texture2D", AssetTypeResolver.Resolve("a/b.dds"));
        Assert.Equal("VRM", AssetTypeResolver.Resolve("a/b.vrm"));
        Assert.Null(AssetTypeResolver.Resolve("a/noextension"));
    }

    [Fact]   // 2
    public void Folder_tree_mirrors_the_assets_folder()
    {
        var project = new ProjectViewModel(SampleAssets());
        Assert.Equal("Assets", project.Folders.Single().Name);
        Assert.Equal(["Models", "Motions", "Profiles", "Scenes", "Shaders", "Textures"],
                     project.Folders.Single().Children.Select(folder => folder.Name));
    }

    [Fact]   // 3
    public void Selecting_a_folder_lists_its_assets_with_type_icons()
    {
        var project = new ProjectViewModel(SampleAssets());
        project.NavigateCommand.Execute("Assets/Profiles");
        Assert.Equal(["GlobalVolume", "Interior"], project.Items.Select(item => item.Name));
        Assert.All(project.Items, item => Assert.Equal("VolumeProfile", item.AssetType));
        Assert.All(project.Items, item => Assert.False(string.IsNullOrEmpty(item.IconKey)));
    }

    [Fact]   // 4
    public void Breadcrumbs_follow_the_selected_folder_and_navigate_back()
    {
        var project = new ProjectViewModel(SampleAssets());
        project.NavigateCommand.Execute("Assets/Models/Sponza");
        Assert.Equal(["Assets", "Models", "Sponza"], project.Breadcrumbs.Select(crumb => crumb.Name));
        project.NavigateCommand.Execute(project.Breadcrumbs[1].RelativePath);
        Assert.Equal("Assets/Models", project.SelectedFolder!.RelativePath);
    }

    [Fact]   // 5
    public void Subfolders_come_first_and_meta_files_are_hidden()
    {
        var project = new ProjectViewModel(SampleAssets());
        project.NavigateCommand.Execute("Assets/Models");
        Assert.Equal([("Sponza", true)], project.Items.Select(item => (item.Name, item.IsFolder)));
        project.Items.Single().OpenCommand.Execute(null);                     // ダブルクリック
        Assert.Equal(["Sponza"], project.Items.Select(item => item.Name));   // Sponza.gltf.meta は出ない
    }

    [Fact]
    public void Selecting_an_audio_clip_puts_it_in_the_asset_selection_but_other_kinds_wait_for_the_double_click()
    {
        var selection = new SDEngine.Editor.Core.Selection.AssetSelectionService();
        var project = new ProjectViewModel(new InMemoryAssetFileSystem("Assets/Audio/chime.wav", "Assets/Audio/Floor.mat"))
        {
            AssetSelection = selection,
        };
        project.NavigateCommand.Execute("Assets/Audio");

        project.SelectItem(project.Items.Single(item => item.Name == "Floor"));
        Assert.Null(selection.Path);
        project.SelectItem(null);
        Assert.Null(selection.Path);
        project.SelectItem(project.Items.Single(item => item.Name == "chime"));
        Assert.Equal("Assets/Audio/chime.wav", selection.Path);
    }

    [Fact]
    public void Selecting_another_kind_after_an_audio_clip_clears_the_audio_selection_but_keeps_other_selections()
    {
        var selection = new SDEngine.Editor.Core.Selection.AssetSelectionService();
        var project = new ProjectViewModel(new InMemoryAssetFileSystem("Assets/Audio/chime.wav", "Assets/Audio/Floor.mat", "Assets/Audio/Wood.png"))
        {
            AssetSelection = selection,
        };
        project.NavigateCommand.Execute("Assets/Audio");

        project.SelectItem(project.Items.Single(item => item.Name == "chime"));
        project.SelectItem(null);
        Assert.Equal("Assets/Audio/chime.wav", selection.Path);
        project.SelectItem(project.Items.Single(item => item.Name == "Wood"));
        Assert.Null(selection.Path);

        // ダブルクリックで出した Material は、ほかの行を選んでも残る（今までの動き）。
        project.Items.Single(item => item.Name == "Floor").OpenCommand.Execute(null);
        project.SelectItem(project.Items.Single(item => item.Name == "Wood"));
        Assert.Equal("Assets/Audio/Floor.mat", selection.Path);
    }

    [Fact]
    public void The_root_is_selected_first_and_folders_are_listed_before_assets()
    {
        var project = new ProjectViewModel(SampleAssets());
        Assert.Equal("Assets", project.SelectedFolder!.RelativePath);
        Assert.Equal(
            ["Models", "Motions", "Profiles", "Scenes", "Shaders", "Textures"],
            project.Items.Select(item => item.Name));
        Assert.All(project.Items, item => Assert.True(item.IsFolder));
        project.NavigateCommand.Execute("Assets/Models/Sponza");
        Assert.Equal([("Sponza", false)], project.Items.Select(item => (item.Name, item.IsFolder)));
        Assert.Equal("Model", project.Items.Single().AssetType);
    }

    [Fact]
    public void Navigating_to_an_unknown_folder_keeps_the_selection()
    {
        var project = new ProjectViewModel(SampleAssets());
        project.NavigateCommand.Execute("Assets/Profiles");
        project.NavigateCommand.Execute("Assets/Nothing");
        Assert.Equal("Assets/Profiles", project.SelectedFolder!.RelativePath);
    }

    [Fact]
    public void A_missing_root_gives_an_empty_project()
    {
        var project = new ProjectViewModel(new InMemoryAssetFileSystem());
        Assert.Empty(project.Folders);
        Assert.Empty(project.Items);
        Assert.Empty(project.Breadcrumbs);
        Assert.Null(project.SelectedFolder);
    }

    [Fact]
    public void Tree_selection_follows_the_selected_folder()
    {
        var project = new ProjectViewModel(SampleAssets());
        var root = project.Folders.Single();
        var profiles = root.Children.Single(folder => folder.Name == "Profiles");
        Assert.True(root.IsSelected);

        project.NavigateCommand.Execute("Assets/Profiles");   // パンくずや一覧からの移動と同じ
        Assert.False(root.IsSelected);
        Assert.True(profiles.IsSelected);

        project.NavigateCommand.Execute("Assets");
        Assert.True(root.IsSelected);
        Assert.False(profiles.IsSelected);
    }

    [Fact]
    public void ClickingAController_SelectsIt()
    {
        var selection = new SDEngine.Editor.Core.Selection.AssetSelectionService();
        var project = new ProjectViewModel(new InMemoryAssetFileSystem("Assets/A.controller", "Assets/B.controller", "Assets/Wood.png"))
        {
            AssetSelection = selection,
        };

        project.SelectItem(project.Items.Single(item => item.Name == "A"));
        Assert.Equal("Assets/A.controller", selection.Path);
        project.SelectItem(project.Items.Single(item => item.Name == "Wood"));
        Assert.Equal("Assets/A.controller", selection.Path);
        project.SelectItem(project.Items.Single(item => item.Name == "B"));
        Assert.Equal("Assets/B.controller", selection.Path);
    }
}

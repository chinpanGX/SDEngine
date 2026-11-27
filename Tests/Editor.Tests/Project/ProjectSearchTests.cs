using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

// FR-PRJ-07: Project の検索。名前の語は and、t: は or、両方は and（Unity と同じ）。t:Mesh は .meta のサブアセットの表から出す。
public sealed class ProjectSearchTests : IDisposable
{
    private readonly List<AssetProject> _projects = [];

    public void Dispose()
    {
        foreach (var project in _projects)
        {
            project.Dispose();
        }
    }

    // サブアセットの表は、本物の .meta（FR-PRJ-05 の形）に置く。AssetDatabase が読むのは実ファイルなので、一時フォルダを使う。
    private ProjectViewModel Project(string search)
    {
        var files = new AssetProject();
        _projects.Add(files);
        foreach (var path in new[]
        {
            "Assets/Profiles/GlobalVolume.volumeprofile",
            "Assets/Profiles/Hall_Box.volumeprofile",
            "Assets/Models/Hall/Hall.gltf",
            "Assets/Textures/Hall_Floor.png",
            "Assets/Textures/Brick.dds",
            "Assets/Motions/Hall_Walk.vrma",
            "Assets/Characters/Avatar.vrm",
            "Assets/Scenes/Hall.scene",
        })
        {
            files.Write(path);
        }
        files.Database.Refresh();   // .meta を作る
        var metaPath = "Assets/Models/Hall/Hall.gltf.meta";
        var meta = MetaFile.Read(files.Read(metaPath)).WithSubAssets(
            [new MetaSubAsset("Mesh", "Hall_Pillar", 1), new MetaSubAsset("Mesh", "Hall_Arch", 2), new MetaSubAsset("Material", "Hall_Stone", 3)]);
        files.Write(metaPath, meta.Write());

        var project = new ProjectViewModel(new PhysicalAssetFileSystem(files.Root), ProjectViewModel.DefaultRoot, files.Database, files.Logs);
        project.SearchText = search;
        return project;
    }

    [Fact]   // 1
    public void Query_splits_name_terms_and_type_filters_case_insensitively()
    {
        var query = AssetSearchQuery.Parse("hall T:volumeprofile");
        Assert.Equal(["hall"], query.NameTerms);
        Assert.Equal(["VolumeProfile"], query.Types);
    }

    [Fact]
    public void Texture_is_an_alias_of_Texture2D_and_unknown_types_are_kept()
    {
        Assert.Equal(["Texture2D", "Banana"], AssetSearchQuery.Parse("t:texture t:Banana").Types);
        Assert.True(AssetSearchQuery.Parse("   ").IsEmpty);
        Assert.True(AssetSearchQuery.Parse("t:").IsEmpty);
    }

    [Fact]   // 2（名前）
    public void Name_search_finds_assets_across_folders()
    {
        Assert.Equal(["Hall", "Hall", "Hall_Box", "Hall_Floor", "Hall_Walk"],
                     Project("HALL").Items.Where(item => item.SubAssetFileId is null).Select(item => item.Name).Order());
    }

    [Fact]   // 3（種類）
    public void Type_filter_narrows_by_asset_type_and_texture_matches_texture2d()
    {
        Assert.Equal(["Brick", "Hall_Floor"], Project("t:Texture").Items.Select(item => item.Name).Order());
        Assert.Equal(["Hall_Walk"], Project("t:AnimationClip").Items.Select(item => item.Name));
        Assert.Equal(["Hall"], Project("t:Scene").Items.Select(item => item.Name));
        Assert.Equal(["Hall"], Project("T:model").Items.Select(item => item.Name));
    }

    [Fact]   // FR-TOON-01: .vrm は VRM の種類で並ぶ
    public void Vrm_files_are_listed_as_the_VRM_type_and_found_by_t_VRM()
    {
        Assert.Equal(["Avatar"], Project("t:VRM").Items.Select(item => item.Name));
        Assert.Equal(["Avatar"], Project("t:vrm avatar").Items.Select(item => item.Name));
        Assert.All(Project("t:VRM").Items, item => Assert.Equal(AssetTypeResolver.Vrm, item.AssetType));
        Assert.DoesNotContain("Avatar", Project("t:Model").Items.Select(item => item.Name));
    }

    [Fact]   // FR-ANIM-01: .vrma は AnimationClip の種類で並び、.meta ができる
    public void Vrma_files_are_listed_as_the_AnimationClip_type_and_get_a_meta()
    {
        var animations = Project("t:AnimationClip").Items;
        Assert.Equal(["Hall_Walk"], animations.Select(item => item.Name));
        Assert.All(animations, item => Assert.Equal(AssetTypeResolver.AnimationClip, item.AssetType));
        Assert.DoesNotContain("Hall_Walk", Project("t:Model").Items.Select(item => item.Name));

        var files = new AssetProject();
        _projects.Add(files);
        files.Write("Assets/Motions/Walk.vrma");
        files.Database.Refresh();
        Assert.Contains("\nModelImporter:", files.Read("Assets/Motions/Walk.vrma.meta"));
    }

    [Fact]   // 4（両方）
    public void Name_and_type_together_must_both_match()
    {
        Assert.Equal(["Hall_Box"], Project("hall t:VolumeProfile").Items.Select(item => item.Name));
    }

    [Fact]   // 5（種類: サブアセット）
    public void Mesh_type_lists_sub_assets_from_the_meta_table()
    {
        var items = Project("t:Mesh pillar").Items;
        Assert.Equal(["Hall_Pillar"], items.Select(item => item.Name));
        var reference = items.Single().SubAssetFileId;
        Assert.NotNull(reference);
        Assert.Equal("Assets/Models/Hall/Hall.gltf", reference.ParentPath);
        Assert.Equal(1, reference.FileId);
        Assert.Equal(["Hall_Arch", "Hall_Pillar"], Project("t:Mesh").Items.Select(item => item.Name).Order());
    }

    [Fact]
    public void Mesh_and_Material_types_together_list_only_mesh_sub_assets()
    {
        // サブアセットの対象は Mesh だけ。Material を t: に足しても、Material のサブアセットは出ない。
        Assert.Equal(["Hall_Arch", "Hall_Pillar"], Project("t:Material t:Mesh").Items.Select(item => item.Name).Order());
        Assert.Empty(Project("t:Material").Items);
    }

    [Fact]
    public void Dropping_on_the_empty_list_while_searching_does_not_move_into_the_selected_folder()
    {
        var project = Project("brick");
        var brick = project.Items.Single(item => item.Name == "Brick");
        project.MoveToCurrentFolder([brick]);
        Assert.True(_projects[^1].Exists("Assets/Textures/Brick.dds"));
        Assert.False(_projects[^1].Exists("Assets/Brick.dds"));
    }

    [Fact]   // 6
    public void Several_names_are_and_and_several_types_are_or()
    {
        Assert.Equal(["Hall_Floor"], Project("hall floor").Items.Select(item => item.Name));
        Assert.Equal(["Brick", "GlobalVolume", "Hall_Box", "Hall_Floor"],
                     Project("t:Texture t:VolumeProfile").Items.Select(item => item.Name).Order());
    }

    [Fact]   // 7
    public void Unknown_type_matches_nothing_without_error()
    {
        Assert.Empty(Project("t:Banana").Items);
        Assert.Empty(Project("t:Material").Items);   // 03 では当たるアセットが無い
    }

    [Fact]
    public void Clearing_the_search_returns_to_the_selected_folder()
    {
        var project = Project("hall");
        Assert.True(project.IsSearching);
        project.NavigateCommand.Execute("Assets/Profiles");   // 検索中でも、パンくずやツリーで移れる。移ると検索は終わる
        Assert.False(project.IsSearching);
        Assert.Equal("", project.SearchText);
        Assert.Equal(["GlobalVolume", "Hall_Box"], project.Items.Select(item => item.Name));

        project.SearchText = "brick";
        Assert.Equal(["Brick"], project.Items.Select(item => item.Name));
        project.SearchText = "";
        Assert.False(project.IsSearching);
        Assert.Equal(["GlobalVolume", "Hall_Box"], project.Items.Select(item => item.Name));
        Assert.Equal("Assets/Profiles", project.SelectedFolder!.RelativePath);
    }
}

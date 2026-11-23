using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-PRJ-05: GUID と .meta。移動やリネームのあとも GUID が変わらない（CPU テスト）。
public sealed class AssetDatabaseTests : IDisposable
{
    private readonly AssetProject _project = new();

    public void Dispose()
    {
        _project.Dispose();
    }

    [Fact]
    public void Refresh_makes_a_meta_with_a_new_guid_for_each_asset_that_has_none()
    {
        _project.Write("Assets/Textures/Brick.png");
        _project.Write("Assets/Models/Sponza.gltf");
        _project.Write("Assets/Shaders/Common.hlsl");   // 対象の外

        _project.Database.Refresh();

        Assert.Equal(2, _project.Database.Count);
        Assert.NotEqual(_project.Guid("Assets/Textures/Brick.png"), _project.Guid("Assets/Models/Sponza.gltf"));
        Assert.StartsWith("fileFormatVersion: 2\nguid: " + _project.Guid("Assets/Textures/Brick.png") + "\n", _project.Read("Assets/Textures/Brick.png.meta"));
        Assert.False(_project.Exists("Assets/Shaders/Common.hlsl.meta"));
        Assert.Empty(_project.Warnings);
    }

    [Fact]
    public void Every_target_kind_gets_a_meta_including_fbx_and_vrma()
    {
        string[] paths =
        [
            "Assets/A.scene", "Assets/A.volumeprofile", "Assets/A.mat", "Assets/A.renderpipeline", "Assets/A.png", "Assets/A.dds",
            "Assets/A.gltf", "Assets/A.glb", "Assets/A.fbx", "Assets/A.vrm", "Assets/A.vrma",
        ];
        foreach (var path in paths)
        {
            _project.Write(path);
        }

        _project.Database.Refresh();

        Assert.All(paths, path => Assert.True(_project.Exists(path + ".meta"), path));
        Assert.Contains("\nModelImporter:", _project.Read("Assets/A.fbx.meta"));
        Assert.Contains("\nModelImporter:", _project.Read("Assets/A.vrma.meta"));
        Assert.Contains("\nDefaultImporter:", _project.Read("Assets/A.scene.meta"));
        Assert.Contains("\nNativeFormatImporter:", _project.Read("Assets/A.volumeprofile.meta"));
    }

    [Fact]
    public void Refreshing_again_keeps_the_guids_and_does_not_rewrite_the_meta()
    {
        _project.Write("Assets/Textures/Brick.png");
        _project.Database.Refresh();
        var guid = _project.Guid("Assets/Textures/Brick.png");
        var meta = _project.Read("Assets/Textures/Brick.png.meta");

        _project.Database.Refresh();

        Assert.Equal(guid, _project.Guid("Assets/Textures/Brick.png"));
        Assert.Equal(meta, _project.Read("Assets/Textures/Brick.png.meta"));
        Assert.True(_project.Database.TryGetPath(guid, out var path));
        Assert.Equal("Assets/Textures/Brick.png", path);
    }

    [Fact]   // 受け入れ条件 1、2 (1): リネーム
    public void Renaming_in_the_editor_keeps_the_guid_and_moves_the_meta_too()
    {
        _project.Write("Assets/Textures/Brick.png");
        _project.Database.Refresh();
        var guid = _project.Guid("Assets/Textures/Brick.png");

        var result = _project.Database.Rename("Assets/Textures/Brick.png", "Wall");

        Assert.True(result.Succeeded);
        Assert.Equal("Assets/Textures/Wall.png", result.NewPath);   // 拡張子は元のまま
        Assert.False(_project.Exists("Assets/Textures/Brick.png"));
        Assert.False(_project.Exists("Assets/Textures/Brick.png.meta"));
        Assert.True(_project.Exists("Assets/Textures/Wall.png.meta"));
        Assert.Equal(guid, _project.Guid("Assets/Textures/Wall.png"));
        Assert.False(_project.Database.TryGetGuid("Assets/Textures/Brick.png", out _));
        Assert.Equal(guid.ToString(), MetaFile.Read(_project.Read("Assets/Textures/Wall.png.meta")).Guid.ToString());
    }

    [Fact]   // 受け入れ条件 1、2 (1): 移動
    public void Moving_in_the_editor_keeps_the_guid_and_moves_the_meta_too()
    {
        _project.Write("Assets/Textures/Brick.png");
        _project.MakeFolder("Assets/Other");
        _project.Database.Refresh();
        var guid = _project.Guid("Assets/Textures/Brick.png");

        var result = _project.Database.Move("Assets/Textures/Brick.png", "Assets/Other");

        Assert.True(result.Succeeded);
        Assert.Equal("Assets/Other/Brick.png", result.NewPath);
        Assert.True(_project.Exists("Assets/Other/Brick.png.meta"));
        Assert.False(_project.Exists("Assets/Textures/Brick.png.meta"));
        Assert.Equal(guid, _project.Guid("Assets/Other/Brick.png"));
    }

    [Fact]
    public void Moving_or_renaming_a_folder_keeps_the_guids_of_everything_inside()
    {
        _project.Write("Assets/Models/Sponza/Sponza.gltf");
        _project.Write("Assets/Models/Sponza/Brick.png");
        _project.MakeFolder("Assets/Archive");
        _project.Database.Refresh();
        var gltf = _project.Guid("Assets/Models/Sponza/Sponza.gltf");
        var png = _project.Guid("Assets/Models/Sponza/Brick.png");

        Assert.True(_project.Database.Rename("Assets/Models/Sponza", "Atrium").Succeeded);
        Assert.True(_project.Database.Move("Assets/Models/Atrium", "Assets/Archive").Succeeded);

        Assert.Equal(gltf, _project.Guid("Assets/Archive/Atrium/Sponza.gltf"));
        Assert.Equal(png, _project.Guid("Assets/Archive/Atrium/Brick.png"));
        Assert.True(_project.Exists("Assets/Archive/Atrium/Sponza.gltf.meta"));
    }

    [Fact]   // 受け入れ条件 2 (2): 外部で .meta と一緒に移動
    public void An_external_move_together_with_the_meta_keeps_the_guid()
    {
        _project.Write("Assets/Textures/Brick.png");
        _project.Database.Refresh();
        var guid = _project.Guid("Assets/Textures/Brick.png");

        _project.ExternalMoveWithMeta("Assets/Textures/Brick.png", "Assets/Other/Brick.png");
        _project.Database.Refresh();

        Assert.Equal(guid, _project.Guid("Assets/Other/Brick.png"));
        Assert.True(_project.Database.TryGetPath(guid, out var path));
        Assert.Equal("Assets/Other/Brick.png", path);
        Assert.Empty(_project.Warnings);
    }

    [Fact]   // 受け入れ条件 3: .meta を置き去りにした移動は、削除と新規
    public void An_external_move_that_leaves_the_meta_behind_is_a_delete_and_a_new_asset()
    {
        _project.Write("Assets/Textures/Brick.png");
        _project.Database.Refresh();
        var oldGuid = _project.Guid("Assets/Textures/Brick.png");

        _project.ExternalMoveFileOnly("Assets/Textures/Brick.png", "Assets/Other/Brick.png");
        _project.Database.Refresh();

        Assert.False(_project.Database.TryGetPath(oldGuid, out _));   // 古い GUID は消える
        Assert.NotEqual(oldGuid, _project.Guid("Assets/Other/Brick.png"));
        Assert.True(_project.Exists("Assets/Other/Brick.png.meta"));   // 新しい場所に、新しい GUID の .meta ができる
        Assert.Equal(1, _project.Database.Count);
    }

    [Fact]
    public void A_copied_meta_with_the_same_guid_gives_the_one_found_later_a_new_guid_and_a_warning()
    {
        _project.Write("Assets/Textures/Brick.png");
        _project.Database.Refresh();
        var guid = _project.Guid("Assets/Textures/Brick.png");
        _project.Write("Assets/Textures/Brick_copy.png");
        File.Copy(_project.Full("Assets/Textures/Brick.png.meta"), _project.Full("Assets/Textures/Brick_copy.png.meta"));

        _project.Database.Refresh();

        Assert.Equal(guid, _project.Guid("Assets/Textures/Brick.png"));   // 先に見つかった方は、そのまま
        Assert.NotEqual(guid, _project.Guid("Assets/Textures/Brick_copy.png"));
        Assert.Equal(2, _project.Database.Count);
        var warning = Assert.Single(_project.Warnings);
        Assert.Contains("Brick_copy.png", warning.Message);
        Assert.Equal(_project.Guid("Assets/Textures/Brick_copy.png").ToString(),
                     MetaFile.Read(_project.Read("Assets/Textures/Brick_copy.png.meta")).Guid.ToString());

        _project.Database.Refresh();   // 直ったあとは、もう警告しない
        Assert.Single(_project.Warnings);
    }

    [Fact]
    public void A_meta_that_cannot_be_read_is_warned_about_and_left_alone()
    {
        _project.Write("Assets/Textures/Brick.png");
        _project.Write("Assets/Textures/Brick.png.meta", "guid: [broken");

        _project.Database.Refresh();

        Assert.Equal(0, _project.Database.Count);
        Assert.Equal("guid: [broken", _project.Read("Assets/Textures/Brick.png.meta"));
        Assert.Single(_project.Warnings);
    }

    [Fact]
    public void Moving_to_a_place_that_has_the_same_name_does_nothing()
    {
        _project.Write("Assets/Textures/Brick.png", "from");
        _project.Write("Assets/Other/Brick.png", "target");
        _project.Database.Refresh();
        var guid = _project.Guid("Assets/Textures/Brick.png");

        var result = _project.Database.Move("Assets/Textures/Brick.png", "Assets/Other");

        Assert.False(result.Succeeded);
        Assert.Contains("Assets/Other/Brick.png", result.Message);
        Assert.Equal("from", _project.Read("Assets/Textures/Brick.png"));
        Assert.Equal("target", _project.Read("Assets/Other/Brick.png"));
        Assert.Equal(guid, _project.Guid("Assets/Textures/Brick.png"));
    }

    [Fact]
    public void Renaming_to_a_name_that_exists_or_is_not_allowed_does_nothing()
    {
        _project.Write("Assets/Brick.png");
        _project.Write("Assets/Wall.png");
        _project.Database.Refresh();

        Assert.False(_project.Database.Rename("Assets/Brick.png", "Wall").Succeeded);
        Assert.False(_project.Database.Rename("Assets/Brick.png", "").Succeeded);
        Assert.False(_project.Database.Rename("Assets/Brick.png", "a/b").Succeeded);
        Assert.False(_project.Database.Rename("Assets/Brick.png", "..").Succeeded);
        Assert.True(_project.Exists("Assets/Brick.png"));
        Assert.True(_project.Exists("Assets/Brick.png.meta"));
    }

    [Fact]
    public void A_folder_cannot_move_into_itself_and_the_assets_folder_cannot_move()
    {
        _project.Write("Assets/Models/A/A.gltf");
        _project.MakeFolder("Assets/Models/A/Sub");
        _project.Database.Refresh();

        Assert.False(_project.Database.Move("Assets/Models/A", "Assets/Models/A/Sub").Succeeded);
        Assert.False(_project.Database.Move("Assets/Models/A", "Assets/Models/A").Succeeded);
        Assert.False(_project.Database.Move("Assets", "Assets/Models").Succeeded);
        Assert.False(_project.Database.Rename("Assets", "Stuff").Succeeded);
        Assert.True(_project.Exists("Assets/Models/A/A.gltf"));
    }

    [Fact]
    public void Moving_to_the_folder_it_is_already_in_changes_nothing()
    {
        _project.Write("Assets/Brick.png");
        _project.Database.Refresh();
        var guid = _project.Guid("Assets/Brick.png");

        var result = _project.Database.Move("Assets/Brick.png", "Assets");

        Assert.True(result.Succeeded);
        Assert.Equal("Assets/Brick.png", result.NewPath);
        Assert.Equal(guid, _project.Guid("Assets/Brick.png"));
        Assert.Empty(_project.Warnings);
    }

    [Fact]
    public void A_file_that_is_not_an_asset_moves_without_a_meta()
    {
        _project.Write("Assets/Shaders/Common.hlsl");
        _project.MakeFolder("Assets/Other");
        _project.Database.Refresh();

        Assert.True(_project.Database.Move("Assets/Shaders/Common.hlsl", "Assets/Other").Succeeded);
        Assert.True(_project.Exists("Assets/Other/Common.hlsl"));
        Assert.False(_project.Exists("Assets/Other/Common.hlsl.meta"));
    }

    [Fact]
    public void A_reference_value_is_resolved_to_a_path()
    {
        _project.Write("Assets/Profiles/Sky.volumeprofile");
        _project.Database.Refresh();
        var guid = _project.Guid("Assets/Profiles/Sky.volumeprofile");

        Assert.Equal("Assets/Profiles/Sky.volumeprofile", _project.Database.ResolvePath(guid.ToString()));
        Assert.Equal("Assets/Profiles/Sky.volumeprofile", _project.Database.ResolvePath("Assets\\Profiles\\Sky.volumeprofile"));   // パスで保存した古い値
        Assert.Null(_project.Database.ResolvePath("00000000000000000000000000000001"));   // 表に無い GUID は「見つからない」
    }

    [Fact]
    public void A_sub_asset_entry_without_all_keys_is_skipped_with_a_warning()
    {
        using var project = new AssetProject();
        project.Write("Assets/Models/Bad.gltf");
        File.WriteAllText(
            project.Full("Assets/Models/Bad.gltf.meta"),
            "fileFormatVersion: 2\nguid: 0123456789abcdef0123456789abcdef\nModelImporter:\n  subAssets:\n  - type: Mesh\n    name: A\n    fileID: 1\n  - type: Mesh\n    name: B\n");

        project.Database.Refresh();

        Assert.True(project.Database.TryGetGuid("Assets/Models/Bad.gltf", out _));
        Assert.Contains(project.Warnings, entry => entry.Message.Contains("subAssets"));
    }}

using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-PRJ-05（D-VOL-11）: パスで保存した Volume の Profile と Profile の Texture のパラメータを、読み込むときに GUID に直す
public sealed class PathReferenceMigrationTests : IDisposable
{
    private readonly VolumeFixtures.Rig _rig = new(VolumeFixtures.ProfilePath);

    public void Dispose()
    {
        _rig.Dispose();
    }

    private AssetDatabase RefreshedDatabase()
    {
        var database = new AssetDatabase(_rig.Root);
        database.Refresh();
        return database;
    }

    [Fact]
    public void The_profile_path_of_a_volume_becomes_the_guid_of_its_meta()
    {
        var database = RefreshedDatabase();
        database.TryGetGuid(VolumeFixtures.ProfilePath, out var guid);
        var dirtyBefore = _rig.Scene.IsDirty;

        var count = PathReferenceMigration.MigrateVolumeProfileReferences(_rig.Scene, database);

        Assert.Equal(1, count);
        Assert.Equal(guid.ToString(), _rig.VolumeData.Get("profile")!.GetValue<string>());
        Assert.Equal(dirtyBefore, _rig.Scene.IsDirty);   // 読み込みの置き換えなので、未保存の印は変えない
    }

    [Fact]
    public void A_migrated_scene_still_finds_the_profile_through_the_guid_and_follows_a_rename()
    {
        var database = RefreshedDatabase();
        PathReferenceMigration.MigrateVolumeProfileReferences(_rig.Scene, database);
        var guidText = _rig.VolumeData.Get("profile")!.GetValue<string>();
        var store = new VolumeProfileStore(_rig.Schema, _rig.Root, null, database);

        Assert.NotNull(store.Find(guidText));

        Assert.True(database.Rename(VolumeFixtures.ProfilePath, "Moved").Succeeded);
        var afterRename = new VolumeProfileStore(_rig.Schema, _rig.Root, null, database);

        Assert.NotNull(afterRename.Find(guidText));   // 名前が変わっても、GUID で引ける
        Assert.True(afterRename.Exists(guidText));
        Assert.Null(afterRename.Find("00000000000000000000000000000001", out var error));
        Assert.NotNull(error);
    }

    [Fact]
    public void A_path_without_a_meta_and_a_value_that_is_already_a_guid_are_left_as_they_are()
    {
        var database = RefreshedDatabase();
        _rig.VolumeData.Set("profile", JsonValue.Create("Assets/Profiles/NoMeta.volumeprofile"));
        Assert.Equal(0, PathReferenceMigration.MigrateVolumeProfileReferences(_rig.Scene, database));
        Assert.Equal("Assets/Profiles/NoMeta.volumeprofile", _rig.VolumeData.Get("profile")!.GetValue<string>());

        database.TryGetGuid(VolumeFixtures.ProfilePath, out var guid);
        _rig.VolumeData.Set("profile", JsonValue.Create(guid.ToString()));
        Assert.Equal(0, PathReferenceMigration.MigrateVolumeProfileReferences(_rig.Scene, database));

        _rig.VolumeData.Set("profile", JsonValue.Create(string.Empty));
        Assert.Equal(0, PathReferenceMigration.MigrateVolumeProfileReferences(_rig.Scene, database));
    }

    [Fact]
    public void A_texture_parameter_of_a_profile_becomes_a_guid_reference()
    {
        _rig.WriteFile("Assets/Textures/Mask.png", "x");
        var database = RefreshedDatabase();
        database.TryGetGuid("Assets/Textures/Mask.png", out var guid);
        var profile = VolumeProfileSerializer.Read(VolumeSamples.SampleText, _rig.Schema);
        var mask = profile.Find(VolumeSamples.All)!.Parameters["mask"];
        Assert.Equal("Assets/Textures/Mask.png", mask.Value!.GetValue<string>());

        var count = PathReferenceMigration.MigrateProfileReferences(profile, database);

        Assert.Equal(1, count);
        var reference = Assert.IsType<JsonObject>(mask.Value);
        Assert.Equal(guid.ToString(), reference["guid"]!.GetValue<string>());
        Assert.Equal(PathReferenceMigration.TextureMainFileId, reference["fileID"]!.GetValue<long>());
        Assert.False(profile.IsDirty);

        // 保存して読み直しても、同じ GUID の参照（{fileID, guid, type: 3}）になる
        var again = VolumeProfileSerializer.Read(VolumeProfileSerializer.Write(profile), _rig.Schema);
        Assert.Equal(guid.ToString(), again.Find(VolumeSamples.All)!.Parameters["mask"].Value!["guid"]!.GetValue<string>());
        Assert.Contains("guid: " + guid, VolumeProfileSerializer.Write(profile));
    }

    [Fact]
    public void A_texture_saved_by_the_old_migration_with_file_id_2800000_becomes_the_main_asset_id()
    {
        _rig.WriteFile("Assets/Textures/Mask.png", "x");
        var database = RefreshedDatabase();
        database.TryGetGuid("Assets/Textures/Mask.png", out var guid);
        var profile = VolumeProfileSerializer.Read(VolumeSamples.SampleText, _rig.Schema);
        var mask = profile.Find(VolumeSamples.All)!.Parameters["mask"];
        VolumeProfileCommands.Set(profile, VolumeSamples.All, "mask", true, new JsonObject { ["guid"] = guid.ToString(), ["fileID"] = 2800000L }).Do();

        var count = PathReferenceMigration.MigrateProfileReferences(profile, database);

        Assert.Equal(1, count);
        Assert.Equal(PathReferenceMigration.TextureMainFileId, mask.Value!["fileID"]!.GetValue<long>());
        var catalog = new SDEngine.Editor.Core.Inspector.AssetReferenceCatalog(database, new SDEngine.Editor.Core.Project.PhysicalAssetFileSystem(_rig.Root));
        Assert.Equal("Mask", catalog.FindName(mask.Value));
    }

    [Fact]
    public void A_file_id_2800000_of_a_missing_guid_is_left_as_it_is()
    {
        var database = RefreshedDatabase();
        var profile = VolumeSerializerSample();
        var mask = profile.Find(VolumeSamples.All)!.Parameters["mask"];
        VolumeProfileCommands.Set(profile, VolumeSamples.All, "mask", true, new JsonObject { ["guid"] = AssetGuid.NewId().ToString(), ["fileID"] = 2800000L }).Do();

        Assert.Equal(0, PathReferenceMigration.MigrateProfileReferences(profile, database));
        Assert.Equal(2800000L, mask.Value!["fileID"]!.GetValue<long>());
    }

    private VolumeProfileDocument VolumeSerializerSample() => VolumeProfileSerializer.Read(VolumeSamples.SampleText, _rig.Schema);

    // ---- 実際の読み込みの経路（エディタが使う、シーンを読む処理と Profile の置き場）で GUID に直ること ----

    [Fact]
    public void Loading_the_test_scene_with_a_database_turns_the_volume_profile_path_into_a_guid()
    {
        var database = RefreshedDatabase();
        database.TryGetGuid(VolumeFixtures.ProfilePath, out var guid);
        var scenePath = _rig.FullPath("Assets/Scenes/Level.scene");
        Directory.CreateDirectory(Path.GetDirectoryName(scenePath)!);
        File.WriteAllText(scenePath, SDEngine.Editor.Core.Data.SceneYaml.Write(_rig.Scene, _rig.Schema));
        var scene = new SDEngine.Editor.Core.Data.SceneDocument();

        SDEngine.Editor.Core.Settings.TestSceneOptions.FromArgs(["--test-scene", scenePath])
            .Apply(scene, new SDEngine.Editor.Core.Selection.SelectionService(), _rig.Schema, database);

        var volume = scene.Entities().Select(entity => entity.FindComponent("Volume")).First(component => component is not null)!;
        Assert.Equal(guid.ToString(), volume.Get("profile")!.GetValue<string>());
    }

    [Fact]
    public void Opening_a_profile_through_the_store_turns_its_texture_path_into_a_guid_reference()
    {
        _rig.WriteFile("Assets/Textures/Mask.png", "x");
        var database = RefreshedDatabase();
        database.TryGetGuid("Assets/Textures/Mask.png", out var guid);
        var store = new VolumeProfileStore(_rig.Schema, _rig.Root, null, database);

        var profile = store.Find(VolumeFixtures.ProfilePath)!;

        var reference = Assert.IsType<JsonObject>(profile.Find(VolumeSamples.All)!.Parameters["mask"].Value);
        Assert.Equal(guid.ToString(), reference["guid"]!.GetValue<string>());
        Assert.False(profile.IsDirty);
    }

    [Fact]
    public void New_and_clone_write_the_guid_when_the_new_profile_file_has_a_meta_and_the_path_when_it_has_not()
    {
        _rig.WriteFile("Assets/Profiles/Made.volumeprofile", VolumeSamples.SampleText);
        var database = RefreshedDatabase();
        database.TryGetGuid("Assets/Profiles/Made.volumeprofile", out var guid);
        var store = new VolumeProfileStore(_rig.Schema, _rig.Root, null, database);

        Assert.Equal(guid.ToString(), store.ReferenceFor("Assets/Profiles/Made.volumeprofile"));
        Assert.Equal("Assets/Profiles/Unsaved.volumeprofile", store.ReferenceFor(@"Assets\Profiles\Unsaved.volumeprofile"));

        var editorStore = new VolumeProfileStore(_rig.Schema, _rig.Root, null, database);
        var context = new SDEngine.Editor.Core.Inspector.ComponentEditContext(
            _rig.Scene, _rig.Entity.Id, _rig.Undo, _rig.Browser, _rig.Schema, editorStore);
        _rig.Undo.Execute(SDEngine.Editor.Core.Inspector.Volume.VolumeInspectorCommands.AssignNewProfile(
            context, editorStore, "Assets/Profiles/Made.volumeprofile", source: null));
        Assert.Equal(guid.ToString(), _rig.ProfileValue);
        _rig.Undo.Undo();
        _rig.Undo.Execute(SDEngine.Editor.Core.Inspector.Volume.VolumeInspectorCommands.AssignNewProfile(
            context, editorStore, "Assets/Profiles/Fresh.volumeprofile", source: null));
        Assert.Equal("Assets/Profiles/Fresh.volumeprofile", _rig.ProfileValue);
    }

    [Fact]
    public void The_store_uses_the_root_of_the_table_so_a_guid_profile_is_found_when_the_given_root_differs()
    {
        var database = RefreshedDatabase();
        database.TryGetGuid(VolumeFixtures.ProfilePath, out var guid);
        var otherRoot = Path.Combine(Path.GetTempPath(), "sdengine-other-" + Guid.NewGuid().ToString("N"));
        var store = new VolumeProfileStore(_rig.Schema, otherRoot, null, database);

        Assert.Equal(database.Root, store.ProjectRoot);
        Assert.True(store.Exists(guid.ToString()));
        Assert.NotNull(store.Find(guid.ToString(), out var error));
        Assert.Null(error);
        Assert.Equal(guid.ToString(), store.ReferenceFor(VolumeFixtures.ProfilePath));
    }
}

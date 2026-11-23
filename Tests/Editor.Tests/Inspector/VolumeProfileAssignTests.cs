using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-INS-07（補助）: Volume の Profile の欄に、既にある Profile を割り当てる。ドロップと選択リスト。profile は GUID の文字列で保存する（D-VOL-11）。
public sealed class VolumeProfileAssignTests
{
    [Fact]
    public void Dropping_a_volume_profile_stores_its_guid_and_undo_restores_the_old_value()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var profile = new AssetDragData(AssetGuid.NewId(), AssetDragData.MainAssetFileId, AssetTypeResolver.VolumeProfile);

        Assert.True(rig.Editor.Profile.CanAccept(profile));
        Assert.True(rig.Editor.Profile.Drop(profile));

        Assert.Equal(profile.Guid.ToString(), rig.ProfileValue);
        Assert.Equal(1, rig.Undo.UndoCount);
        rig.Undo.Undo();
        Assert.Equal(VolumeFixtures.ProfilePath, rig.ProfileValue);
        rig.Undo.Redo();
        Assert.Equal(profile.Guid.ToString(), rig.ProfileValue);
    }

    [Fact]
    public void Other_types_and_sub_assets_are_not_accepted_and_the_same_profile_adds_no_undo_entry()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var texture = new AssetDragData(AssetGuid.NewId(), 0, AssetTypeResolver.Texture2D);
        var sub = new AssetDragData(AssetGuid.NewId(), 5, AssetTypeResolver.VolumeProfile);

        Assert.False(rig.Editor.Profile.Drop(texture));
        Assert.False(rig.Editor.Profile.Drop(sub));
        Assert.False(rig.Editor.Profile.Drop(null));
        Assert.Equal(VolumeFixtures.ProfilePath, rig.ProfileValue);
        Assert.Equal(0, rig.Undo.UndoCount);

        var profile = new AssetDragData(AssetGuid.NewId(), 0, AssetTypeResolver.VolumeProfile);
        rig.Editor.Profile.Drop(profile);
        rig.Editor.Profile.Drop(profile);
        Assert.Equal(1, rig.Undo.UndoCount);
    }

    [Fact]
    public void Assigning_none_empties_the_profile()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);

        rig.Editor.Profile.Assign(null);

        Assert.Equal(string.Empty, rig.ProfileValue);
        Assert.False(rig.Editor.Profile.HasProfile);
        rig.Undo.Undo();
        Assert.Equal(VolumeFixtures.ProfilePath, rig.ProfileValue);
        Assert.True(rig.Editor.Profile.HasProfile);
    }

    [Fact]
    public void The_picker_lists_the_projects_volume_profiles_and_choosing_one_loads_it()
    {
        using var project = new AssetProject();
        project.Write(VolumeFixtures.ProfilePath, VolumeSamples.SampleText);
        project.Write("Assets/Textures/Brick.dds");
        project.Database.Refresh();
        var schema = VolumeFixtures.Schema;
        var store = new VolumeProfileStore(schema, project.Root, new DirtyAssetTracker(), project.Database);
        var scene = new SceneDocument();
        var entity = scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [
            SampleScenes.Info(schema, "Global Volume"), ComponentData.CreateDefault(schema, "Transform"), ComponentData.CreateDefault(schema, "Volume")]);
        var undo = new UndoStack();
        var catalog = new AssetReferenceCatalog(project.Database, new PhysicalAssetFileSystem(project.Root));
        var context = new ComponentEditContext(scene, entity.Id, undo, null, schema, store, catalog);
        using var editor = new VolumeEditorViewModel(scene.Find(entity.Id)!.FindComponent("Volume")!, context);

        var picker = editor.Profile.CreatePicker();
        Assert.Equal(["None", "Sky"], picker.Items.Select(item => item.Name));   // テクスチャは出ない

        picker.Choose(picker.Items[1]);

        Assert.True(project.Database.TryGetGuid(VolumeFixtures.ProfilePath, out var guid));
        Assert.Equal(guid.ToString(), scene.Find(entity.Id)!.FindComponent("Volume")!.Get("profile")!.GetValue<string>());
        Assert.True(editor.Profile.HasProfile);
        Assert.Equal(1, undo.UndoCount);
        undo.Undo();
        Assert.False(editor.Profile.HasProfile);
    }
}

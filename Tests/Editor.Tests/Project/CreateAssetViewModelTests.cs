using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

// Project の Create。作った直後に (a) 選択され名前を編集でき .meta がある、(b) Inspector の ViewModel にプロパティが並ぶ、
// (c) 1 つ変えて保存し読み直すと完全一致する。作成は Undo に積まない。Scene は (a) と中身（Main Camera と Directional Light）を確かめる。
public sealed class CreateAssetViewModelTests : IDisposable
{
    private readonly AssetProject _files = new();
    private readonly SchemaDocument _sceneSchema = SampleScenes.LoadSchema();
    private readonly SchemaDocument _volumeSchema = VolumeSamples.LoadSchema();
    private readonly UndoStack _undo = new();

    public void Dispose()
    {
        _files.Dispose();
    }

    private sealed class Editor
    {
        public required ProjectViewModel Project { get; init; }

        public required AssetFactory Factory { get; init; }

        public required AssetSelectionService Selection { get; init; }

        public required CreateAssetViewModel Create { get; init; }

        public required MaterialStore Materials { get; init; }

        public required VolumeProfileStore Profiles { get; init; }
    }

    private Editor Open(SchemaDocument schema, string folder = "Assets/Profiles")
    {
        _files.MakeFolder(folder);
        _files.Database.Refresh();
        var project = new ProjectViewModel(new PhysicalAssetFileSystem(_files.Root), ProjectViewModel.DefaultRoot, _files.Database, _files.Logs);
        project.NavigateCommand.Execute(folder);
        var selection = new AssetSelectionService();
        var factory = new AssetFactory(_files.Database, schema);
        return new Editor
        {
            Project = project,
            Factory = factory,
            Selection = selection,
            Create = new CreateAssetViewModel(factory, project, selection),
            Materials = new MaterialStore(_files.Root),
            Profiles = new VolumeProfileStore(schema, _files.Root, null, _files.Database),
        };
    }

    private InspectorViewModel Inspect(Editor editor, SchemaDocument schema)
    {
        return new InspectorViewModel(
            new SceneDocument(), new SelectionService(), _undo, schema, profiles: editor.Profiles, materials: editor.Materials,
            assetSelection: editor.Selection);
    }

    [Theory]
    [InlineData(AssetKind.Scene, "New Scene.scene", "DefaultImporter", null)]
    [InlineData(AssetKind.VolumeProfile, "New Volume Profile.volumeprofile", "NativeFormatImporter", 11400000L)]
    [InlineData(AssetKind.Material, "New Material.mat", "NativeFormatImporter", 2100000L)]
    [InlineData(AssetKind.PhysicsMaterial, "New Physics Material.physicMaterial", "NativeFormatImporter", 13400000L)]
    [InlineData(AssetKind.AnimatorController, "New Animator Controller.controller", "NativeFormatImporter", 9100000L)]
    [InlineData(AssetKind.AudioMixer, "NewAudioMixer.mixer", "NativeFormatImporter", 24100000L)]
    [InlineData(AssetKind.AvatarMask, "New Avatar Mask.mask", "NativeFormatImporter", 31900000L)]
    public void Create_selects_the_new_asset_and_writes_its_meta(AssetKind kind, string fileName, string importer, long? mainObjectFileId)   // (a)
    {
        var editor = Open(_sceneSchema);

        editor.Create.CreateCommand.Execute(kind);

        var path = "Assets/Profiles/" + fileName;
        Assert.Equal(path, editor.Selection.Path);
        Assert.True(editor.Project.IsRenaming(path));
        Assert.True(_files.Exists(path));
        var meta = MetaFile.Read(_files.Read(path + ".meta"));
        Assert.Equal(importer, meta.ImporterName);
        Assert.Equal(mainObjectFileId, meta.MainObjectFileId);
        Assert.True(_files.Database.TryGetGuid(path, out var guid));
        Assert.Equal(guid, meta.Guid);
        Assert.Contains(editor.Project.Items, item => item.RelativePath == path);
    }

    // スクリプトは、作った直後に名前の編集を始めない。一覧のリネームは 1 ファイルだけを動かすので、組と型の名前がずれるため。
    [Theory]
    [InlineData(AssetKind.ScriptComponent, "NewComponent", ".h")]
    [InlineData(AssetKind.ScriptSystem, "NewSystem", ".cpp")]
    public void Create_of_a_script_selects_it_without_renaming_and_keeps_files_and_type_name_matched(AssetKind kind, string typeName, string extension)
    {
        var editor = Open(_sceneSchema);

        var created = editor.Create.Execute(kind)!.Value;

        var stem = "Assets/Profiles/" + typeName;
        Assert.Equal(stem + extension, created.Path);
        Assert.Equal(created.Path, editor.Selection.Path);
        Assert.Null(editor.Project.RenamingItem);
        editor.Project.CommitRename();   // 編集中でないので、Enter でも何も動かない
        Assert.True(_files.Exists(stem + ".cpp"));
        Assert.Contains(typeName, _files.Read(stem + ".cpp"));
        if (kind == AssetKind.ScriptComponent)
        {
            Assert.True(_files.Exists(stem + ".h"));
            Assert.Contains("struct " + typeName, _files.Read(stem + ".h"));
            Assert.Contains($"#include \"{typeName}.h\"", _files.Read(stem + ".cpp"));
        }
    }

    [Fact]
    public void New_scene_has_a_main_camera_and_a_directional_light()
    {
        var editor = Open(_sceneSchema);
        var created = editor.Create.Execute(AssetKind.Scene)!.Value;

        var entities = new SceneSerializer(_sceneSchema).Deserialize(_files.Read(created.Path), out _);

        var camera = entities.Single(entity => new EntityInfoView(entity.FindComponent("EntityInfo")!).Name == "Main Camera");
        Assert.NotNull(camera.FindComponent("Camera"));
        Assert.Equal("MainCamera", new EntityInfoView(camera.FindComponent("EntityInfo")!).Tag);
        Assert.Equal(new System.Numerics.Vector3(0, 1, -10), new TransformView(camera.FindComponent("Transform")!).LocalPosition);

        var sun = entities.Single(entity => new EntityInfoView(entity.FindComponent("EntityInfo")!).Name == "Directional Light");
        var light = sun.FindComponent("Light")!;
        Assert.Equal("Directional", light.Get("type")!.GetValue<string>());
        Assert.Equal(100000d, light.Get("intensity")!.GetValue<double>());
        Assert.Equal(new System.Numerics.Vector3(0, 3, 0), new TransformView(sun.FindComponent("Transform")!).LocalPosition);
        Assert.Equal(2, entities.Count);
    }

    [Fact]
    public void Names_take_the_smallest_unused_number_ignoring_case()
    {
        var editor = Open(_volumeSchema);
        _files.Write("Assets/Profiles/NEW MATERIAL 1.MAT");   // 大小は無視して重なりとして扱う

        var first = editor.Create.Execute(AssetKind.Material)!.Value;
        var second = editor.Create.Execute(AssetKind.Material)!.Value;
        var third = editor.Create.Execute(AssetKind.Material)!.Value;

        Assert.Equal("Assets/Profiles/New Material.mat", first.Path);
        Assert.Equal("Assets/Profiles/New Material 2.mat", second.Path);
        Assert.Equal("Assets/Profiles/New Material 3.mat", third.Path);
    }

    [Fact]
    public void Create_goes_to_the_open_folder_and_works_without_a_runtime()
    {
        var editor = Open(_volumeSchema, "Assets/Look");

        var created = editor.Create.Execute(AssetKind.VolumeProfile)!.Value;

        Assert.Equal("Assets/Look/New Volume Profile.volumeprofile", created.Path);
        Assert.True(_files.Exists(created.Path));
    }

    [Theory]
    [InlineData(AssetKind.Scene)]
    [InlineData(AssetKind.VolumeProfile)]
    [InlineData(AssetKind.Material)]
    public void Inspector_shows_the_new_asset(AssetKind kind)   // (b)
    {
        var editor = Open(_sceneSchema);
        using var inspector = Inspect(editor, _sceneSchema);

        var created = editor.Create.Execute(kind)!.Value;

        switch (kind)
        {
            case AssetKind.Scene:
                var scene = Assert.IsType<SceneAssetInspectorViewModel>(inspector.AssetInfo);
                Assert.Equal("New Scene", scene.Name);
                Assert.Equal(created.Path, scene.Path);
                Assert.Null(inspector.Material);
                break;
            case AssetKind.VolumeProfile:
                var profile = Assert.IsType<VolumeProfileAssetInspectorViewModel>(inspector.AssetInfo);
                Assert.Equal(created.Path, profile.Path);
                Assert.Empty(profile.Overrides.Components);
                Assert.True(profile.Overrides.CanAddOverride);
                break;
            default:
                var material = Assert.IsType<LitMaterialInspectorViewModel>(inspector.Material);
                Assert.Equal(
                    ["Shader", "Surface Type", "Alpha Clipping", "Double Sided", "Base Map", "Metallic Map", "Smoothness", "Normal Map", "Occlusion Map", "Emission"],
                    material.VisibleRows.Select(row => row.Label));
                Assert.Null(inspector.AssetInfo);
                break;
        }
    }

    [Fact]
    public void Material_edit_save_and_reload_round_trips_exactly()   // (c)
    {
        var editor = Open(_volumeSchema);
        using var inspector = Inspect(editor, _volumeSchema);
        var created = editor.Create.Execute(AssetKind.Material)!.Value;
        var material = Assert.IsType<LitMaterialInspectorViewModel>(inspector.Material);
        var smoothness = material.Sections[1].Rows.OfType<MaterialSliderRowViewModel>().Single(row => row.Label == "Smoothness");
        Assert.Equal(0.5f, smoothness.Value);

        smoothness.Value = 0.8f;
        var document = editor.Materials.Open(created.Path);
        Assert.True(document.IsDirty);
        document.Save();

        var reloaded = MaterialSerializer.Load(_files.Full(created.Path));
        Assert.Equal(0.8f, reloaded.GetFloat("_Smoothness"));
        Assert.Equal(_files.Read(created.Path), MaterialSerializer.Write(reloaded));
        Assert.Equal(MaterialSerializer.Write(document), MaterialSerializer.Write(reloaded));
    }

    [Fact]
    public void Volume_profile_edit_save_and_reload_round_trips_exactly()   // (c)
    {
        var editor = Open(_volumeSchema);
        using var inspector = Inspect(editor, _volumeSchema);
        var created = editor.Create.Execute(AssetKind.VolumeProfile)!.Value;
        var profile = Assert.IsType<VolumeProfileAssetInspectorViewModel>(inspector.AssetInfo);

        _undo.Execute(VolumeProfileCommands.AddComponent(profile.Profile, VolumeSamples.All));
        Assert.Single(profile.Overrides.Components);
        Assert.True(profile.Profile.IsDirty);
        profile.Save();

        var reloaded = VolumeProfileSerializer.Load(_files.Full(created.Path), _volumeSchema);
        Assert.Equal([VolumeSamples.All], reloaded.Components.Select(component => component.TypeName));
        Assert.Equal(_files.Read(created.Path), VolumeProfileSerializer.Write(reloaded));
    }

    [Fact]
    public void Create_is_not_on_the_undo_stack()
    {
        var editor = Open(_sceneSchema);
        using var inspector = Inspect(editor, _sceneSchema);

        foreach (var kind in Enum.GetValues<AssetKind>())
        {
            editor.Create.Execute(kind);
        }

        Assert.False(_undo.CanUndo);
        Assert.Equal(0, _undo.UndoCount);
    }

    [Fact]
    public void Files_written_by_Create_are_reported_so_the_watcher_ignores_them()
    {
        var editor = Open(_volumeSchema);
        var ledger = new OwnWriteLedger();
        editor.Factory.FileWritten += ledger.Record;
        _files.Database.FileWritten += ledger.Record;

        var created = editor.Create.Execute(AssetKind.Material)!.Value;

        Assert.True(ledger.IsOwnWrite(_files.Full(created.Path)));
        Assert.True(ledger.IsOwnWrite(_files.Full(created.Path + ".meta")));
    }

    [Fact]
    public void AssetNaming_picks_the_smallest_unused_number()
    {
        var taken = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { "A.mat", "A 1.mat", "A 3.mat" };

        Assert.Equal("B", AssetNaming.MakeUnique("B", ".mat", taken.Contains));
        Assert.Equal("A 2", AssetNaming.MakeUnique("A", ".mat", taken.Contains));
    }
}

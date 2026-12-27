using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.RenderPipeline;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

// アセットの削除。ごみ箱は、一時フォルダへ移す偽物を使う。
public sealed class AssetDeleterTests
{
    private const string MissingProfile = "Missing (Volume Profile)";

    [Fact]
    public void DeleteRemovesFilesMetaTableAndItems()
    {
        using var rig = new Rig();
        var project = rig.Open("Assets/A.png", "Assets/B.png", "Assets/C.png");
        var kept = rig.Files.Guid("Assets/C.png");

        Assert.True(project.Delete(Rows(project, "Assets/A.png", "Assets/B.png")));

        Assert.Equal(
            ["Assets/A.png", "Assets/A.png.meta", "Assets/B.png", "Assets/B.png.meta"], rig.Relative(Assert.Single(rig.Bin.Sent)));
        foreach (var path in new[] { "Assets/A.png", "Assets/B.png" })
        {
            Assert.False(rig.Files.Exists(path));
            Assert.False(rig.Files.Exists(path + ".meta"));
            Assert.False(rig.Files.Database.TryGetGuid(path, out _));
        }
        Assert.Equal(["Assets/C.png"], project.Items.Select(item => item.RelativePath));
        Assert.Equal(kept, rig.Files.Guid("Assets/C.png"));
        Assert.True(rig.Files.Exists("Assets/C.png.meta"));
    }

    [Fact]
    public void DeleteFolderRemovesAssetsInsideOnly()
    {
        using var rig = new Rig();
        var project = rig.Open("Assets/A/x.png", "Assets/A/Sub/y.png", "Assets/AB/z.png");
        project.NavigateCommand.Execute("Assets/A/Sub");

        Assert.True(project.DeleteFolder(Folder(project, "Assets/A")));

        Assert.False(rig.Files.Database.TryGetGuid("Assets/A/x.png", out _));
        Assert.False(rig.Files.Database.TryGetGuid("Assets/A/Sub/y.png", out _));
        Assert.True(rig.Files.Database.TryGetGuid("Assets/AB/z.png", out _));
        Assert.True(rig.Files.Exists("Assets/AB/z.png"));
        Assert.Equal("Assets", project.SelectedFolder?.RelativePath);
    }

    [Fact]
    public void DeleteFolderSelectsNearestRemainingParent()
    {
        using var rig = new Rig();
        var project = rig.Open("Assets/P/Q/R/x.png");
        project.NavigateCommand.Execute("Assets/P/Q/R");

        Assert.True(project.DeleteFolder(Folder(project, "Assets/P/Q")));

        Assert.Equal("Assets/P", project.SelectedFolder?.RelativePath);
    }

    [Fact]
    public void ParentAndChildAreSentOnce()
    {
        using var rig = new Rig();
        rig.Open("Assets/A/x.png");

        Assert.True(rig.Deleter.Delete(["Assets/A/x.png", "Assets/A", "Assets/A"]));

        Assert.Equal(["Assets/A"], rig.Relative(Assert.Single(rig.Bin.Sent)));
        Assert.Equal(["Assets/A"], Assert.Single(rig.Prompt.Asked));
        Assert.Empty(rig.Files.Warnings);
    }

    [Fact]
    public void CancelChangesNothing()
    {
        using var rig = new Rig();
        rig.WriteMaterial("Assets/M.mat");
        var project = rig.Open("Assets/A.png");
        rig.Materials.Open("Assets/M.mat").SetFloat("_Metallic", 0.5f);
        var guids = (rig.Files.Guid("Assets/A.png"), rig.Files.Guid("Assets/M.mat"));
        rig.Prompt.Answer = false;

        Assert.False(project.Delete(Rows(project, "Assets/A.png", "Assets/M.mat")));

        Assert.Equal(["Assets/A.png", "Assets/M.mat"], Assert.Single(rig.Prompt.Asked));
        Assert.Empty(rig.Bin.Sent);
        Assert.True(rig.Files.Exists("Assets/A.png.meta"));
        Assert.True(rig.Files.Exists("Assets/M.mat.meta"));
        Assert.Equal(guids, (rig.Files.Guid("Assets/A.png"), rig.Files.Guid("Assets/M.mat")));
        Assert.Equal(["Assets/A.png", "Assets/M.mat"], project.Items.Select(item => item.RelativePath));
        Assert.Single(rig.Tracker.DirtyAssets);
    }

    [Fact]
    public void OpenSceneAndRootAreKept()
    {
        using var rig = new Rig();
        rig.Open("Assets/S/Main.scene", "Assets/B.png");
        rig.Context.Scene.SetFilePath(rig.Files.Full("Assets/S/Main.scene"));

        Assert.True(rig.Deleter.Delete(["Assets/S/Main.scene", "Assets/B.png"]));
        Assert.False(rig.Files.Exists("Assets/B.png"));
        Assert.Contains("Assets/S/Main.scene", Assert.Single(rig.Files.Warnings).Message, StringComparison.Ordinal);

        Assert.False(rig.Deleter.Delete(["Assets/S"]));
        Assert.Equal(2, rig.Files.Warnings.Count());
        Assert.Contains("Assets/S ", rig.Files.Warnings.Last().Message, StringComparison.Ordinal);

        Assert.False(rig.Deleter.Delete(["Assets"]));
        Assert.Equal(3, rig.Files.Warnings.Count());
        Assert.Contains("Assets ", rig.Files.Warnings.Last().Message, StringComparison.Ordinal);

        Assert.Single(rig.Prompt.Asked);
        Assert.True(rig.Files.Exists("Assets/S/Main.scene"));
    }

    [Theory]
    [InlineData("Assets/../Outside.txt")]
    [InlineData("AssetsOther/Outside.txt")]
    [InlineData("Assets/None.png")]
    public void OutsideAndAbsentPathsAreRefused(string path)
    {
        using var rig = new Rig();
        rig.Files.Write("Outside.txt");
        rig.Files.Write("AssetsOther/Outside.txt");
        rig.Open();

        Assert.False(rig.Deleter.Delete([path]));

        Assert.Single(rig.Files.Warnings);
        Assert.Empty(rig.Prompt.Asked);
        Assert.Empty(rig.Bin.Sent);
    }

    [Fact]
    public void OpenPrefabsAndReturnSceneAreKept()
    {
        using var rig = new Rig(PrefabTestContext.WithNestedPrefab("Outer", "Inner"));
        rig.Open("Assets/Main.scene", "Assets/B.png");
        rig.Context.Scene.SetFilePath(rig.Files.Full("Assets/Main.scene"));
        Assert.True(rig.Context.Stage.Open("Assets/Outer.prefab"));
        Assert.True(rig.Context.Stage.OpenGuid(rig.Files.Guid("Assets/Inner.prefab").ToString()));

        Assert.True(rig.Deleter.Delete(["Assets/Main.scene", "Assets/Outer.prefab", "Assets/Inner.prefab", "Assets/B.png"]));

        Assert.True(rig.Files.Exists("Assets/Main.scene"));
        Assert.True(rig.Files.Exists("Assets/Outer.prefab"));
        Assert.True(rig.Files.Exists("Assets/Inner.prefab"));
        Assert.False(rig.Files.Exists("Assets/B.png"));
        Assert.Equal(3, rig.Files.Warnings.Count());
    }

    [Fact]
    public void UnsavedSceneDoesNotBlock()
    {
        using var rig = new Rig();
        var project = rig.Open("Assets/B.png");
        Assert.Null(rig.Context.Scene.FilePath);

        Assert.True(project.Delete(Rows(project, "Assets/B.png")));

        Assert.False(rig.Files.Exists("Assets/B.png"));
        Assert.Empty(rig.Files.Warnings);
    }

    [Fact]
    public void DeletedMaterialIsNotSavedBack()
    {
        using var rig = new Rig();
        rig.WriteMaterial("Assets/M.mat");
        var project = rig.Open();
        rig.Materials.Open("Assets/M.mat").SetFloat("_Metallic", 0.5f);
        rig.Context.AssetSelection.Select("Assets/M.mat");
        Assert.Single(rig.Tracker.DirtyAssets);

        Assert.True(project.Delete(Rows(project, "Assets/M.mat")));
        Assert.Empty(rig.Tracker.DirtyAssets);
        rig.Tracker.SaveAll();

        Assert.False(rig.Files.Exists("Assets/M.mat"));
        Assert.Null(rig.Context.AssetSelection.Path);
        Assert.Null(rig.Materials.Find("Assets/M.mat"));
    }

    [Fact]
    public void DeletedFolderClosesDocumentsInside()
    {
        using var rig = new Rig();
        const string profile = "Assets/D/Sub/P.volumeprofile";
        rig.WriteMaterial("Assets/D/M.mat");
        rig.WriteMaterial("Assets/DX/N.mat");
        rig.Files.Write(profile, VolumeSamples.SampleText);
        var project = rig.Open();
        rig.Materials.Open("Assets/D/M.mat").SetFloat("_Metallic", 0.5f);
        rig.Materials.Open("Assets/DX/N.mat").SetFloat("_Metallic", 0.5f);
        VolumeProfileCommands.SetActive(rig.Profiles.Find(profile)!, VolumeSamples.All, false).Do();
        Assert.Equal(3, rig.Tracker.DirtyAssets.Count);

        Assert.True(project.DeleteFolder(Folder(project, "Assets/D")));
        Assert.Equal(["N"], rig.Tracker.DirtyAssets.Select(asset => asset.Name));
        rig.Tracker.SaveAll();

        Assert.False(rig.Files.Exists("Assets/D"));
        Assert.Equal(0.5f, MaterialSerializer.Load(rig.Files.Full("Assets/DX/N.mat")).GetFloat("_Metallic"));
        Assert.Null(rig.Profiles.FindOpen(profile));
    }

    [Fact]
    public void FailureWithNothingRemovedKeepsEverything()
    {
        using var rig = new Rig();
        rig.WriteMaterial("Assets/M.mat");
        var project = rig.Open();
        rig.Materials.Open("Assets/M.mat").SetFloat("_Metallic", 0.5f);
        var guid = rig.Files.Guid("Assets/M.mat");
        rig.Bin.FailAfter = 0;

        Assert.False(project.Delete(Rows(project, "Assets/M.mat")));

        Assert.True(rig.Files.Exists("Assets/M.mat"));
        Assert.Equal(guid, rig.Files.Guid("Assets/M.mat"));
        Assert.Equal(["Assets/M.mat"], project.Items.Select(item => item.RelativePath));
        Assert.Single(rig.Tracker.DirtyAssets);
        Assert.Single(rig.Files.Warnings);
        Assert.Empty(rig.Deleted);
    }

    [Fact]
    public void PartialFailureClosesOnlyRemoved()
    {
        using var rig = new Rig();
        rig.WriteMaterial("Assets/M.mat");
        rig.WriteMaterial("Assets/N.mat");
        var project = rig.Open();
        rig.Materials.Open("Assets/M.mat").SetFloat("_Metallic", 0.5f);
        rig.Materials.Open("Assets/N.mat").SetFloat("_Metallic", 0.5f);
        rig.Bin.FailAfter = 2;

        Assert.True(project.Delete(Rows(project, "Assets/M.mat", "Assets/N.mat")));
        rig.Tracker.SaveAll();

        Assert.False(rig.Files.Exists("Assets/M.mat"));
        Assert.False(rig.Files.Exists("Assets/M.mat.meta"));
        Assert.False(rig.Files.Database.TryGetGuid("Assets/M.mat", out _));
        Assert.True(rig.Files.Database.TryGetGuid("Assets/N.mat", out _));
        Assert.Equal(0.5f, MaterialSerializer.Load(rig.Files.Full("Assets/N.mat")).GetFloat("_Metallic"));
        Assert.Contains("Assets/N.mat", Assert.Single(rig.Files.Warnings).Message, StringComparison.Ordinal);
        Assert.Equal(["Assets/M.mat"], Assert.Single(rig.Deleted));
    }

    [Fact]
    public void UndoHistoryIsUnchanged()
    {
        using var rig = new Rig(PrefabTestContext.WithEntity("Ground"));
        var project = rig.Open("Assets/A.png");
        rig.Context.Edit("Ground", "Transform", "localPosition.0", JsonValue.Create(1.0f));
        rig.Context.Edit("Ground", "Transform", "localPosition.0", JsonValue.Create(2.0f));
        rig.Context.Undo.Undo();

        Assert.True(project.Delete(Rows(project, "Assets/A.png")));

        Assert.Equal(1, rig.Context.Undo.UndoCount);
        Assert.Equal(1, rig.Context.Undo.RedoCount);
    }

    [Fact]
    public void ReferencesBecomeMissing()
    {
        using var references = new ReferenceRig("""
            [{"name":"albedo","ftype":"ref","ref":{"kind":"asset","assetType":"Texture2D"},"default":null,"meta":{}}]
            """);
        references.Component.Field<AssetReferenceFieldViewModel>("albedo").Assign(references.Drag(ReferenceRig.TexturePath));
        var selection = new SelectionService();
        var assetSelection = new AssetSelectionService();
        var tracker = new DirtyAssetTracker();
        using var bin = new FolderRecycleBin();
        using var inspector = new InspectorViewModel(
            references.Scene, selection, references.Undo, references.Schema, assets: references.Catalog, assetSelection: assetSelection);
        using var hierarchy = new HierarchyViewModel(references.Scene, selection);
        var deleter = new AssetDeleter(
            references.Database, bin, new StubPrompt(), references.Scene, null, new MaterialStore(references.Root, tracker),
            new VolumeProfileStore(references.Schema, references.Root, tracker, references.Database), assetSelection, new LogStore());
        AssetDeletion.Connect(
            new ProjectViewModel(), deleter, references.Database, new OpenAssetDocuments(tracker, new FakeRuntimeChannel(), null, null),
            inspector, hierarchy);
        selection.Set([references.Owner.Id], references.Owner.Id);
        string Text() => inspector.Components.Single().Field<AssetReferenceFieldViewModel>("albedo").DisplayText;
        Assert.Equal("Brick", Text());

        Assert.True(deleter.Delete([ReferenceRig.TexturePath]));

        Assert.Equal("Missing (Texture2D)", Text());
        Assert.Equal([references.Owner.Id], selection.Selected);
    }

    [Fact]
    public void VolumeProfileReferenceBecomesMissing()
    {
        using var rig = new VolumeRig();
        rig.Files.Write(VolumeFixtures.ProfilePath, VolumeSamples.SampleText);
        rig.Files.Database.Refresh();
        rig.SelectVolume(rig.Files.Guid(VolumeFixtures.ProfilePath).ToString());
        Assert.Equal("Sky", rig.ProfileText);

        Assert.True(rig.Deleter.Delete([VolumeFixtures.ProfilePath]));

        Assert.Equal(MissingProfile, rig.ProfileText);
        Assert.False(rig.Inspector.Volume!.Profile.HasProfile);
        Assert.Equal([rig.Volume], rig.Context.Selection.Selected);
    }

    [Fact]
    public void DefaultVolumeProfileReferenceBecomesMissing()
    {
        using var rig = new VolumeRig();
        rig.Files.Write(VolumeFixtures.ProfilePath, VolumeSamples.SampleText);
        rig.Files.Database.Refresh();
        var guid = rig.Files.Guid(VolumeFixtures.ProfilePath).ToString();
        RenderPipelineAssetCommands.Set(
            rig.Pipeline, "Profile", values => values with { DefaultVolumeProfile = new RenderPipelineAssetReference(0, guid) }).Do();
        rig.Context.AssetSelection.Select(VolumeRig.PipelinePath);
        string Text() => ((RenderPipelineAssetInspectorViewModel)rig.Inspector.AssetView!).Rows.OfType<RenderPipelineAssetReferenceRow>().Single().DisplayText;
        Assert.Equal("Sky", Text());

        Assert.True(rig.Deleter.Delete([VolumeFixtures.ProfilePath]));

        Assert.Equal(MissingProfile, Text());
        Assert.Equal(VolumeRig.PipelinePath, rig.Context.AssetSelection.Path);
    }

    [Fact]
    public void DeletedNewProfileBecomesMissing()
    {
        using var rig = new VolumeRig();
        rig.SelectVolume("");
        rig.Inspector.Volume!.Profile.NewCommand.Execute(null);
        rig.Tracker.SaveAll();
        rig.Files.Database.Refresh();
        var path = rig.Inspector.Volume!.Profile.Path;
        Assert.True(rig.Files.Exists(path));
        var name = Path.GetFileNameWithoutExtension(path);
        Assert.Equal(name, rig.ProfileText);

        Assert.True(rig.Deleter.Delete([path]));
        Assert.Equal(path, rig.Inspector.Volume!.Profile.Path);
        Assert.Equal(MissingProfile, rig.ProfileText);
        Assert.False(rig.Inspector.Volume!.Profile.HasProfile);

        rig.Files.Write(path, VolumeSamples.SampleText);
        rig.Inspector.Refresh();
        Assert.Equal(name, rig.ProfileText);
    }

    [Fact]
    public void RedoOfNewProfileMakesItUnsavedAgain()
    {
        using var rig = new VolumeRig();
        rig.SelectVolume("");
        rig.Inspector.Volume!.Profile.NewCommand.Execute(null);
        rig.Tracker.SaveAll();
        var path = rig.Inspector.Volume!.Profile.Path;
        Assert.True(rig.Deleter.Delete([path]));

        rig.Context.Undo.Undo();
        Assert.Empty(rig.Tracker.DirtyAssets);
        rig.Context.Undo.Redo();
        Assert.Single(rig.Tracker.DirtyAssets);
        Assert.False(rig.Files.Exists(path));

        rig.Tracker.SaveAll();
        Assert.True(rig.Files.Exists(path));
    }

    [Fact]
    public void ConnectClosesDocumentsAndRefreshesHierarchy()
    {
        using var rig = new Rig(PrefabTestContext.WithInstance("Box"));
        new InputManagerAssetDocument(rig.Files.Full("Assets/Input.asset")).Save();
        var project = rig.Open();
        var documents = new OpenAssetDocuments(rig.Tracker, new FakeRuntimeChannel(), null, null);
        AssetDeletion.Connect(project, rig.Deleter, rig.Files.Database, documents, rig.Context.InspectorFor("Box"), rig.Context.Hierarchy);
        InputManagerAssetCommands.Add(documents.OpenInputManager(rig.Files.Full("Assets/Input.asset"))!).Do();
        Assert.Single(rig.Tracker.DirtyAssets);
        Assert.Equal(PrefabState.Root, rig.Context.Row("Box").PrefabState);

        Assert.True(project.Delete(Rows(project, "Assets/Input.asset", "Assets/Box.prefab")));
        Assert.Empty(rig.Tracker.DirtyAssets);
        rig.Tracker.SaveAll();

        Assert.False(rig.Files.Exists("Assets/Input.asset"));
        Assert.Equal(PrefabState.Missing, rig.Context.Row("Box").PrefabState);
    }

    [Fact]
    public void ClosedMaterialStopsSending()
    {
        using var rig = new Rig();
        rig.WriteMaterial("Assets/M.mat");
        var project = rig.Open();
        var channel = new FakeRuntimeChannel(connected: true);
        using var bridge = new MaterialSyncBridge(rig.Materials, channel);
        var document = rig.Materials.Open("Assets/M.mat");
        document.SetFloat("_Metallic", 0.25f);
        var sent = channel.SentEnvelopes.Count;
        Assert.Equal(1, sent);

        Assert.True(project.Delete(Rows(project, "Assets/M.mat")));
        document.SetFloat("_Metallic", 0.5f);

        Assert.Equal(sent, channel.SentEnvelopes.Count);
    }

    private static List<AssetItemViewModel> Rows(ProjectViewModel project, params string[] paths)
    {
        return [.. paths.Select(path => project.Items.Single(item => item.RelativePath == path))];
    }

    private static FolderNodeViewModel Folder(ProjectViewModel project, string path)
    {
        var pending = new Queue<FolderNodeViewModel>(project.Folders);
        while (pending.TryDequeue(out var node))
        {
            if (node.RelativePath == path)
            {
                return node;
            }
            foreach (var child in node.Children)
            {
                pending.Enqueue(child);
            }
        }
        throw new InvalidOperationException($"フォルダが無い: {path}");
    }

    private class Rig : IDisposable
    {
        public Rig(PrefabTestContext? context = null)
        {
            Context = context ?? new PrefabTestContext();
            Materials = new MaterialStore(Files.Root, Tracker);
            Profiles = new VolumeProfileStore(VolumeFixtures.Schema, Files.Root, Tracker, Files.Database);
            Deleter = new AssetDeleter(
                Files.Database, Bin, Prompt, Context.Scene, Context.Stage, Materials, Profiles, Context.AssetSelection, Files.Logs);
            Deleter.Deleted += paths => Deleted.Add(paths);
        }

        public PrefabTestContext Context { get; }

        public AssetProject Files => Context.Files;

        public DirtyAssetTracker Tracker { get; } = new();

        public MaterialStore Materials { get; }

        public VolumeProfileStore Profiles { get; }

        public FolderRecycleBin Bin { get; } = new();

        public StubPrompt Prompt { get; } = new();

        public AssetDeleter Deleter { get; }

        public List<IReadOnlyList<string>> Deleted { get; } = [];

        /// <summary>ファイルを置いて表を作り、削除をつないだ Project を開く。</summary>
        public ProjectViewModel Open(params string[] files)
        {
            foreach (var file in files)
            {
                Files.Write(file);
            }
            Files.Database.Refresh();
            return new ProjectViewModel(
                new PhysicalAssetFileSystem(Files.Root), ProjectViewModel.DefaultRoot, Files.Database, Files.Logs) { Deleter = Deleter };
        }

        public void WriteMaterial(string path)
        {
            Files.Write(path, MaterialSerializer.Write(MaterialDocument.CreateLit(Path.GetFileNameWithoutExtension(path))));
        }

        public IEnumerable<string> Relative(IReadOnlyList<string> fullPaths)
        {
            return fullPaths.Select(path => Path.GetRelativePath(Files.Root, path).Replace('\\', '/'));
        }

        public virtual void Dispose()
        {
            Bin.Dispose();
            Context.Dispose();
        }
    }

    /// <summary>Volume を 1 つ持つシーンと Render Pipeline Asset を見る Inspector を、本番と同じ <see cref="AssetDeletion.Connect"/> でつないだもの。</summary>
    private sealed class VolumeRig : Rig
    {
        public const string PipelinePath = "Assets/Settings/Main.renderpipeline";

        private readonly HierarchyViewModel _hierarchy;

        public VolumeRig()
        {
            var schema = VolumeFixtures.Schema;
            Pipeline = new RenderPipelineAssetDocument(Files.Full(PipelinePath));
            Pipeline.Save();
            var documents = new OpenAssetDocuments(Tracker, new FakeRuntimeChannel(), Pipeline, null);
            Volume = Context.Scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [
                SampleScenes.Info(schema, VolumeFixtures.EntityName), ComponentData.CreateDefault(schema, "Transform"),
                ComponentData.CreateDefault(schema, "Volume"),
            ]).Id;
            Inspector = new InspectorViewModel(
                Context.Scene, Context.Selection, Context.Undo, schema, profiles: Profiles,
                assets: new AssetReferenceCatalog(Files.Database, new PhysicalAssetFileSystem(Files.Root)), materials: Materials,
                assetSelection: Context.AssetSelection, pipelineOpener: path => documents.OpenPipeline(Files.Full(path)));
            _hierarchy = new HierarchyViewModel(Context.Scene, Context.Selection);
            AssetDeletion.Connect(Open(), Deleter, Files.Database, documents, Inspector, _hierarchy);
        }

        public RenderPipelineAssetDocument Pipeline { get; }

        public EntityId Volume { get; }

        public InspectorViewModel Inspector { get; }

        public string ProfileText => Inspector.Volume!.Profile.DisplayText;

        public void SelectVolume(string profile)
        {
            Context.Scene.Find(Volume)!.FindComponent("Volume")!.Set("profile", JsonValue.Create(profile));
            Context.Selection.Set([Volume], Volume);
        }

        public override void Dispose()
        {
            Inspector.Dispose();
            _hierarchy.Dispose();
            base.Dispose();
        }
    }

    private sealed class StubPrompt : IAssetDeletePrompt
    {
        public bool Answer { get; set; } = true;

        public List<IReadOnlyList<string>> Asked { get; } = [];

        public bool Confirm(IReadOnlyList<string> paths)
        {
            Asked.Add(paths);
            return Answer;
        }
    }
}

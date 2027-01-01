using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// アセットを削除したときに、開いている文書を閉じる。ファイルが戻ったら、読み直す。
public sealed class OpenAssetDocumentsTests : IDisposable
{
    private readonly AssetProject _files = new();
    private readonly DirtyAssetTracker _tracker = new();
    private readonly FakeRuntimeChannel _channel = new(connected: true);

    public void Dispose() => _files.Dispose();

    [Fact]
    public void ClosedInputManagerIsReadAgain()
    {
        var path = _files.Full("Assets/Settings/Input.asset");
        new InputManagerAssetDocument(path).Save();
        var documents = new OpenAssetDocuments(_tracker, _channel, null, null);
        var first = documents.OpenInputManager(path)!;
        var count = first.Axes.Count;
        InputManagerAssetCommands.Add(first).Do();
        Assert.Single(_tracker.DirtyAssets);

        documents.Close(_files.Full("Assets/Settings"));
        Assert.Empty(_tracker.DirtyAssets);
        var second = documents.OpenInputManager(path)!;

        Assert.NotSame(first, second);
        Assert.Equal(count, second.Axes.Count);
        Assert.Same(second, documents.OpenInputManager(path));
    }

    [Fact]
    public void ClosedPhysicsManagerIsReadAgain()
    {
        var path = _files.Full("Assets/Settings/PhysicsManager.asset");
        new PhysicsManagerAssetDocument(path).Save();
        var documents = new OpenAssetDocuments(_tracker, _channel, null, null);
        var first = documents.OpenPhysicsManager(path)!;
        PhysicsManagerAssetCommands.Set(first, "Fixed Timestep", settings => settings with { FixedTimestep = 0.01f }).Do();
        Assert.Single(_tracker.DirtyAssets);

        documents.Close(_files.Full("Assets/Settings"));
        Assert.Empty(_tracker.DirtyAssets);
        var second = documents.OpenPhysicsManager(path)!;

        Assert.NotSame(first, second);
        Assert.Equal(0.02f, second.Settings.FixedTimestep);
        Assert.Same(second, documents.OpenPhysicsManager(path));
    }

    [Fact]
    public void ClosedEditorBuildSettingsIsReadAgain()
    {
        var path = _files.Full("Assets/Settings/EditorBuildSettings.asset");
        new EditorBuildSettingsDocument(path).Save();
        var documents = new OpenAssetDocuments(_tracker, _channel, null, _files.Database);
        var first = documents.OpenEditorBuildSettings(path)!;
        EditorBuildSettingsCommands.Add(first, "Assets/A.scene", AssetGuid.NewId()).Do();
        Assert.Single(_tracker.DirtyAssets);

        documents.Close(_files.Full("Assets/Settings"));
        Assert.Empty(_tracker.DirtyAssets);
        var second = documents.OpenEditorBuildSettings(path)!;

        Assert.NotSame(first, second);
        Assert.Empty(second.Scenes);
        Assert.Same(second, documents.OpenEditorBuildSettings(path));
    }

    [Fact]
    public void ClosedProjectSettingsIsReadAgain()
    {
        var path = _files.Full("Assets/Settings/ProjectSettings.asset");
        new ProjectSettingsDocument(path).Save();
        var documents = new OpenAssetDocuments(_tracker, _channel, null, null);
        var first = documents.OpenProjectSettings(path)!;
        ProjectSettingsCommands.Set(first, "Change Version", settings => settings with { Version = "9.9.9" }).Do();
        Assert.Single(_tracker.DirtyAssets);

        documents.Close(_files.Full("Assets/Settings"));
        Assert.Empty(_tracker.DirtyAssets);
        var second = documents.OpenProjectSettings(path)!;

        Assert.NotSame(first, second);
        Assert.Equal("0.1.0", second.Settings.Version);
        Assert.Same(second, documents.OpenProjectSettings(path));

        documents.Close(path);
        File.WriteAllText(path, "--- !u!129 &1\nPlayerSettings:\n  companyName: {a: 1}\n");
        Assert.Null(documents.OpenProjectSettings(path));
    }

    [Fact]
    public void PhysicsMaterialIsDirtyUntilSavedAndIsReadAgainAfterClose()
    {
        var path = _files.Full("Assets/Ice.physicMaterial");
        new PhysicsMaterialDocument(path).Save();
        var documents = new OpenAssetDocuments(_tracker, _channel, null, null);
        var first = documents.OpenPhysicsMaterial(path)!;
        Assert.Same(first, documents.OpenPhysicsMaterial(path));
        PhysicsMaterialCommands.Set(first, "Change Bounciness", data => data with { Bounciness = 0.5f }).Do();
        Assert.Same(first, Assert.Single(_tracker.DirtyAssets));

        first.Save();
        Assert.Empty(_tracker.DirtyAssets);
        Assert.Equal(0.5f, PhysicsMaterialSerializer.ReadFile(path).Data.Bounciness);

        PhysicsMaterialCommands.Set(first, "Change Bounciness", data => data with { Bounciness = 1f }).Do();
        documents.Close(_files.Full("Assets"));
        Assert.Empty(_tracker.DirtyAssets);
        var second = documents.OpenPhysicsMaterial(path)!;

        Assert.NotSame(first, second);
        Assert.Equal(0.5f, second.Data.Bounciness);
    }

    [Fact]
    public void ClosedVrmStopsSendingAndIsReadAgain()
    {
        var path = VrmMaterialOverridesTests.CreateVrm(_files.Full("Assets"));
        var documents = new OpenAssetDocuments(_tracker, _channel, null, null);
        var first = documents.OpenVrm(path);
        first.Set(0, "alphaCutoff", [0.25f]);
        Assert.Single(_channel.SentEnvelopes);

        documents.Close(path);
        Assert.Empty(_tracker.DirtyAssets);
        first.Set(0, "alphaCutoff", [0.5f]);
        Assert.Single(_channel.SentEnvelopes);

        var second = documents.OpenVrm(path);
        Assert.NotSame(first, second);
        second.Set(0, "alphaCutoff", [0.75f]);
        Assert.Equal(2, _channel.SentEnvelopes.Count);
        Assert.Same(second, Assert.Single(_tracker.DirtyAssets));
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void ClosedPipelineIsReloadedWhenRestored(bool exists)
    {
        var path = _files.Full("Assets/Main.renderpipeline");
        var pipeline = new RenderPipelineAssetDocument(path);
        pipeline.Save();
        _tracker.Register(pipeline);
        var documents = new OpenAssetDocuments(_tracker, _channel, pipeline, null);
        Assert.Same(pipeline, documents.OpenPipeline(path));
        RenderPipelineAssetCommands.Set(pipeline, "HDR Output", values => values with { HdrOutput = 1 }).Do();
        Assert.Single(_tracker.DirtyAssets);

        documents.Close(path);
        Assert.Empty(_tracker.DirtyAssets);
        if (!exists)
        {
            File.Delete(path);
            Assert.Null(documents.OpenPipeline(path));
            return;
        }

        Assert.Same(pipeline, documents.OpenPipeline(path));
        Assert.Equal(0, pipeline.Values.HdrOutput);
        Assert.False(pipeline.IsDirty);
        RenderPipelineAssetCommands.Set(pipeline, "HDR Output", values => values with { HdrOutput = 1 }).Do();
        Assert.Same(pipeline, Assert.Single(_tracker.DirtyAssets));
    }

    [Fact]
    public void ClosedAnimatorControllerIsReadAgain()
    {
        _files.Write("Assets/Animation/Hero.controller", AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full()));
        _files.Write("Assets/Animation/Broken.controller", AnimatorControllerSamples.Broken());
        var path = _files.Full("Assets/Animation/Hero.controller");
        var documents = new OpenAssetDocuments(_tracker, _channel, null, null);
        List<AnimatorControllerDocument> closed = [];
        documents.AnimatorControllerClosed += closed.Add;
        Assert.Null(documents.FindAnimatorController(path));
        var first = documents.OpenAnimatorController(path)!;
        Assert.Same(first, documents.FindAnimatorController(path));
        AnimatorControllerCommands.Set(first, "Remove State", data => AnimatorControllerEdit.RemoveState(data, 103)).Do();
        Assert.Single(_tracker.DirtyAssets);

        documents.Close(_files.Full("Assets/Animation"));
        Assert.Empty(_tracker.DirtyAssets);
        Assert.Same(first, Assert.Single(closed));
        Assert.Null(documents.FindAnimatorController(path));
        var second = documents.OpenAnimatorController(path)!;

        Assert.NotSame(first, second);
        Assert.Equal(3, second.Data.States.Count);
        Assert.Same(second, documents.OpenAnimatorController(path));
        Assert.Null(documents.OpenAnimatorController(_files.Full("Assets/Animation/Broken.controller")));
        Assert.Null(documents.OpenAnimatorController(_files.Full("Assets/Animation/None.controller")));
    }

    [Fact]
    public void SavedAnimatorController_ReportsTheWrittenFile()
    {
        _files.Write("Assets/Hero.controller", AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full()));
        var path = _files.Full("Assets/Hero.controller");
        var documents = new OpenAssetDocuments(_tracker, _channel, null, null);
        List<string> written = [];
        documents.FileWritten += written.Add;
        var document = documents.OpenAnimatorController(path)!;
        Assert.Same(document, documents.OpenAnimatorController(path));

        document.Save();

        Assert.Equal([path], written);
    }
}

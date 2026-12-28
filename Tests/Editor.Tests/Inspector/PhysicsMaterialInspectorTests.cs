using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.PhysicsMaterial;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// Physics Material の Inspector: 値を変えて Undo で戻る。範囲の外の値は収まる。読めないファイルは出さない。
public sealed class PhysicsMaterialInspectorTests : IDisposable
{
    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();

    public void Dispose()
    {
        _files.Dispose();
    }

    [Fact]
    public void EditAndUndo()
    {
        var document = new PhysicsMaterialDocument();
        using var view = new PhysicsMaterialInspectorViewModel(document, _undo);
        var before = document.Data;
        var steps = new (Action Edit, PhysicsMaterialData After, string Name)[]
        {
            (() => view.DynamicFriction = 0.25f, before with { DynamicFriction = 0.25f }, "Change Dynamic Friction"),
            (() => view.StaticFriction = 0.75f, before with { StaticFriction = 0.75f }, "Change Static Friction"),
            (() => view.Bounciness = 0.5f, before with { Bounciness = 0.5f }, "Change Bounciness"),
            (() => view.FrictionCombine = 2, before with { FrictionCombine = 2 }, "Change Friction Combine"),
            (() => view.BounceCombine = 3, before with { BounceCombine = 3 }, "Change Bounce Combine"),
        };

        foreach (var (edit, after, name) in steps)
        {
            edit();
            Assert.Equal(after, document.Data);
            Assert.Equal(name, _undo.NextUndoName);
            Assert.EndsWith("*", view.Title, StringComparison.Ordinal);

            _undo.Undo();
            Assert.Equal(before, document.Data);
            Assert.False(document.IsDirty);

            _undo.Redo();
            Assert.Equal(after, document.Data);
            _undo.Undo();
        }
        Assert.Equal(PhysicsMaterialOptions.Combines, view.CombineOptions);
    }

    [Fact]
    public void ClampsValues()
    {
        var document = new PhysicsMaterialDocument();
        using var view = new PhysicsMaterialInspectorViewModel(document, _undo);

        view.DynamicFriction = -1f;
        Assert.Equal(0f, view.DynamicFriction);
        view.StaticFriction = -1f;
        Assert.Equal(0f, view.StaticFriction);
        view.StaticFriction = 5f;
        Assert.Equal(5f, view.StaticFriction);
        view.Bounciness = 2f;
        Assert.Equal(1f, view.Bounciness);
        view.Bounciness = -1f;
        Assert.Equal(0f, view.Bounciness);

        // 収めた値が今と同じなら、Undo を積まずに、欄を今の値に戻す。
        var count = _undo.UndoCount;
        var notified = new List<string?>();
        view.PropertyChanged += (_, e) => notified.Add(e.PropertyName);
        view.Bounciness = -3f;
        Assert.Equal(count, _undo.UndoCount);
        Assert.Equal([nameof(view.Bounciness)], notified);
    }

    [Fact]
    public void IgnoresNotANumber()
    {
        var document = new PhysicsMaterialDocument();
        using var view = new PhysicsMaterialInspectorViewModel(document, _undo);
        var before = document.Data;

        view.DynamicFriction = float.NaN;
        view.StaticFriction = float.PositiveInfinity;
        view.Bounciness = float.NegativeInfinity;
        view.Bounciness = float.NaN;
        view.FrictionCombine = -1;
        view.BounceCombine = 4;

        Assert.Equal(before, document.Data);
        Assert.Equal(0, _undo.UndoCount);
        Assert.False(document.IsDirty);
    }

    [Fact]
    public void BrokenFileIsNotShown()
    {
        const string Path = "Assets/Ice.physicMaterial";
        var full = _files.Full(Path);
        new PhysicsMaterialDocument(full).Save();
        var good = File.ReadAllText(full);
        File.WriteAllText(full, good.Replace("m_FrictionCombine: 0", "m_FrictionCombine: 4", StringComparison.Ordinal));
        var broken = File.ReadAllBytes(full);
        Assert.NotEqual(good, File.ReadAllText(full));
        var tracker = new DirtyAssetTracker();
        var documents = new OpenAssetDocuments(tracker, new FakeRuntimeChannel(connected: true), null, null);
        var selection = new AssetSelectionService();
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), _undo, SampleScenes.LoadSchema(), assetSelection: selection,
            physicsMaterialOpener: path => documents.OpenPhysicsMaterial(_files.Full(path)));

        selection.Select(Path);

        Assert.Null(inspector.AssetView);
        Assert.Empty(tracker.DirtyAssets);
        Assert.Equal(broken, File.ReadAllBytes(full));

        File.WriteAllText(full, good);
        selection.Clear();
        selection.Select(Path);

        Assert.IsType<PhysicsMaterialInspectorViewModel>(inspector.AssetView);

        selection.Clear();
        Assert.Null(inspector.AssetView);
    }
}

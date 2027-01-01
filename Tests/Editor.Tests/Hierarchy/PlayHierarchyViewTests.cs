using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>再生と停止で、Hierarchy に出す木を替える（<see cref="PlayHierarchyView"/>）。選択と開いた行を引き継ぐ。</summary>
public sealed class PlayHierarchyViewTests
{
    /// <summary>編集中のシーンは、Crate のインスタンス、Ground、根 R1（子 C1、その子 D1）、根 R2。</summary>
    private sealed class Rig : IDisposable
    {
        private readonly RuntimeEventRouter _router = new(new FakeRuntimeChannel(connected: true));
        private readonly SelectionPruner _pruner;

        public Rig()
        {
            Context.Add("R1");
            Context.Add("C1", "R1");
            Context.Add("D1", "C1");
            Context.Add("R2");
            Edited = new HierarchyViewModel(Scene, Selection, Undo) { PrefabStage = Context.Stage };
            Store = new PlayHierarchyStore(Scene, Selection, PrefabTestContext.Schema);
            Store.Attach(_router, Playback);
            _pruner = new SelectionPruner(Scene, Selection, Store.Document.Contains);
            View = new PlayHierarchyView(Edited, Store, Scene, Selection, Undo);
        }

        public PrefabTestContext Context { get; } = PrefabTestContext.WithInstance("Crate");

        public SceneDocument Scene => Context.Scene;

        public SelectionService Selection => Context.Selection;

        public UndoStack Undo => Context.Undo;

        public PlaybackViewModel Playback { get; } = new(_ => { });

        public HierarchyViewModel Edited { get; }

        public PlayHierarchyStore Store { get; }

        public PlayHierarchyView View { get; }

        public bool ShowsPlay => !ReferenceEquals(View.Current, Edited);

        public string CratePath => Context.PathOfGuid(Context.Instance("Crate").SourcePrefab)!;

        public List<string> RowNames => [.. View.Current.VisibleRows.Select(row => row.Name)];

        public EntityId Id(string name)
        {
            return Context.Entity(name).Id;
        }

        public string NameInScene(EntityId id)
        {
            return Scene.EntityInfo(id).Name;
        }

        public void Select(params EntityId[] ids)
        {
            Selection.Set(ids, ids.Length > 0 ? ids[^1] : null);
        }

        /// <summary>再生を始め、編集中のシーンと同じ木を受ける。</summary>
        public void Play()
        {
            Playback.OnPlayStateChanged(PlaybackViewModel.Playing);
            Store.Apply(PlayHierarchyDiff.Full(Scene));
        }

        public void Stop()
        {
            Playback.OnPlayStateChanged(PlaybackViewModel.Stopped);
        }

        /// <summary>実行中だけのエンティティを、根の最後に足す。</summary>
        public EntityId Spawn(string name)
        {
            var id = EntityId.NewId();
            Store.Apply(new PlayHierarchy
            {
                Scenes = Store.Scenes,
                Entities = [new PlayEntityItem { Id = id.ToString(), Index = Store.Document.Roots.Count, Name = name }],
            });
            return id;
        }

        /// <summary>いまの木を全部消して、別のシーン（番号 1）の 1 つに替える。</summary>
        public void SwitchToOtherScene()
        {
            Store.Apply(new PlayHierarchy
            {
                Scenes = [new PlaySceneItem { Handle = 1, Name = "B", IsActive = true }],
                Removed = [.. Store.Document.Roots.Select(root => root.ToString())],
                Entities = [new PlayEntityItem { Id = EntityId.NewId().ToString(), Scene = 1, Name = "B1" }],
            });
        }

        /// <summary>いまの木を全部消して、編集中のシーンと同じ木に戻す。</summary>
        public void SwitchBack()
        {
            Store.Apply(PlayHierarchyDiff.Full(Scene) with
            {
                Reset = false,
                Removed = [.. Store.Document.Roots.Select(root => root.ToString())],
            });
        }

        /// <summary>全部を送り直すメッセージ。<paramref name="renamed"/> の名前だけを <paramref name="name"/> にする。</summary>
        public PlayHierarchy FullWithName(EntityId renamed, string name)
        {
            var full = PlayHierarchyDiff.Full(Scene);
            return full with { Entities = [.. full.Entities.Select(item => item.Id == renamed.ToString() ? item with { Name = name } : item)] };
        }

        public void Dispose()
        {
            View.Dispose();
            Edited.Dispose();
            _pruner.Dispose();
            _router.Dispose();
            Context.Dispose();
        }
    }

    [Fact]
    public void Stop_RestoresTheTreeSelectionAndExpandedRows()
    {
        using var rig = new Rig();
        rig.Edited.FindRow(rig.Id("C1"))!.IsExpanded = true;
        rig.Select(rig.Id("D1"));
        var before = rig.RowNames;

        rig.Play();
        Assert.True(rig.ShowsPlay);
        rig.SwitchToOtherScene();
        Assert.Empty(rig.Selection.Selected);
        Assert.Equal(["B", "B1"], rig.RowNames);
        rig.Stop();

        Assert.False(rig.ShowsPlay);
        Assert.Equal(before, rig.RowNames);
        Assert.Equal([rig.Id("D1")], rig.Selection.Selected);
        Assert.True(rig.Edited.FindRow(rig.Id("C1"))!.IsExpanded);
    }

    [Fact]
    public void Stop_KeepsTheSelectionMadeWhilePlaying()
    {
        using var rig = new Rig();
        rig.Select(rig.Id("D1"));
        rig.Play();
        rig.Select(rig.Id("R2"));
        // 選択が変わらないことだけを見ると、木が切り替わらなくても通る。
        Assert.True(rig.ShowsPlay);
        rig.Stop();

        Assert.False(rig.ShowsPlay);
        Assert.Equal([rig.Id("R2")], rig.Selection.Selected);
    }

    [Fact]
    public void Stop_WithAPlayOnlySelection_RestoresTheOldSelection()
    {
        using var rig = new Rig();
        rig.Select(rig.Id("D1"));
        rig.Play();
        rig.Select(rig.Spawn("X"));
        rig.Stop();

        Assert.Equal([rig.Id("D1")], rig.Selection.Selected);
    }

    [Fact]
    public void Stop_KeepsAClearedSelection()
    {
        using var rig = new Rig();
        rig.Select(rig.Id("D1"));
        rig.Play();
        rig.Select();
        Assert.True(rig.ShowsPlay);
        rig.Stop();

        Assert.False(rig.ShowsPlay);
        Assert.Empty(rig.Selection.Selected);
    }

    [Fact]
    public void Play_CarriesExpandedRowsAcrossASwitch()
    {
        using var rig = new Rig();
        rig.Edited.FindRow(rig.Id("C1"))!.IsExpanded = true;
        rig.Play();
        Assert.Contains("D1", rig.RowNames);

        rig.SwitchToOtherScene();
        rig.SwitchBack();

        Assert.True(rig.ShowsPlay);
        Assert.True(rig.View.Current.FindRow(rig.Id("C1"))!.IsExpanded);
        Assert.Contains("D1", rig.RowNames);
    }

    [Fact]
    public void Play_EditsGoToTheEditedDocument()
    {
        using var rig = new Rig();
        var (r1, r2) = (rig.Id("R1"), rig.Id("R2"));
        rig.Play();
        var shown = rig.View.Current;
        var undoCount = rig.Undo.UndoCount;
        var playCount = rig.Store.Document.Entities().Count();

        shown.BeginRename(r2);
        shown.EditingRow!.EditingName = "Renamed";
        shown.CommitEditing();
        Assert.Equal("Renamed", rig.NameInScene(r2));
        Assert.Equal(++undoCount, rig.Undo.UndoCount);
        Assert.Equal("R2", rig.Store.Document.EntityInfo(r2).Name);

        var sceneCount = rig.Scene.Entities().Count();
        rig.Select(r2);
        shown.Commands!.Duplicate.Execute(null);
        Assert.Equal(sceneCount + 1, rig.Scene.Entities().Count());
        Assert.Equal(++undoCount, rig.Undo.UndoCount);

        Assert.True(shown.Drop!.Drop([r2], r1, DropPosition.Inside));
        Assert.Equal(r1, rig.Scene.Find(r2)!.Parent);
        Assert.Equal(++undoCount, rig.Undo.UndoCount);
        Assert.Null(rig.Store.Document.Find(r2)!.Parent);

        rig.Select(r2);
        shown.Commands.Delete.Execute(null);
        Assert.False(rig.Scene.Contains(r2));
        Assert.Equal(++undoCount, rig.Undo.UndoCount);
        // 実行中の木は、次のメッセージまで変わらない。
        Assert.True(rig.Store.Document.Contains(r2));
        Assert.Equal(playCount, rig.Store.Document.Entities().Count());
    }

    [Fact]
    public void Play_StructuralCommandsSkipPlayOnlyEntities()
    {
        using var rig = new Rig();
        rig.Play();
        var x = rig.Spawn("X");
        var shown = rig.View.Current;
        // 編集用の木に対して操作すると、X の行が無いので、何も変わらないまま通る。
        Assert.NotNull(shown.FindRow(x));
        var undoCount = rig.Undo.UndoCount;
        var sceneRows = rig.Scene.Entities().Select(entity => (entity.Id, entity.Parent)).ToList();

        rig.Select(x);
        shown.BeginRename(x);
        Assert.Null(shown.EditingRow);
        shown.Commands!.Rename.Execute(null);
        Assert.Null(shown.EditingRow);
        shown.Commands.Duplicate.Execute(null);
        shown.Drop!.Drop([x], rig.Id("R1"), DropPosition.Inside);
        rig.Select(x);
        shown.Commands.Delete.Execute(null);

        Assert.Equal(undoCount, rig.Undo.UndoCount);
        Assert.Equal(sceneRows, rig.Scene.Entities().Select(entity => (entity.Id, entity.Parent)));
    }

    [Fact]
    public void EditedDocumentChanges_KeepPlayOnlySelection()
    {
        using var rig = new Rig();
        rig.Play();
        var x = rig.Spawn("X");
        rig.Select(x);

        rig.Undo.Execute(DeleteEntitiesCommand.Create(rig.Scene, [rig.Id("R2")]));

        Assert.Equal([x], rig.Selection.Selected);
    }

    [Fact]
    public void PrefabMode_ShowsTheStage()
    {
        using var rig = new Rig();
        var (c1, d1, r2) = (rig.Id("C1"), rig.Id("D1"), rig.Id("R2"));
        rig.Edited.FindRow(c1)!.IsExpanded = true;
        rig.Select(d1);
        rig.Play();
        rig.Select(rig.Spawn("X"));

        Assert.True(rig.Context.Stage.Open(rig.CratePath));
        var crate = rig.Scene.Roots[0];
        rig.Store.Apply(PlayHierarchyDiff.Full(rig.Scene));
        rig.Store.Apply(new PlayHierarchy { Scenes = rig.Store.Scenes, Entities = [new PlayEntityItem { Id = crate.ToString(), Name = "Crate2" }] });
        Assert.False(rig.ShowsPlay);
        Assert.Contains("Crate", rig.RowNames);
        Assert.DoesNotContain("R1", rig.RowNames);

        Assert.True(rig.Context.Stage.Close());
        rig.Store.Apply(new PlayHierarchy { Scenes = rig.Store.Scenes, Entities = [new PlayEntityItem { Id = crate.ToString(), Name = "Crate3" }] });
        // 再生用の木は、まだ Prefab の中身。シーンの木が届くまで、編集用を出す。
        Assert.False(rig.ShowsPlay);
        Assert.Contains("R1", rig.RowNames);
        Assert.DoesNotContain("Crate3", rig.RowNames);

        rig.Store.Apply(rig.FullWithName(r2, "R2x"));
        Assert.True(rig.ShowsPlay);
        // 編集中のシーンは未保存なので、見出しには印が付く。
        Assert.Equal("A*", rig.RowNames[0]);
        Assert.Contains("R2x", rig.RowNames);
        Assert.Contains("D1", rig.RowNames);
        Assert.DoesNotContain("X", rig.RowNames);
        Assert.Empty(rig.Selection.Selected);

        rig.Stop();
        Assert.False(rig.ShowsPlay);
        Assert.True(rig.Edited.FindRow(c1)!.IsExpanded);
        Assert.Equal([d1], rig.Selection.Selected);
    }

    [Fact]
    public void PrefabMode_KeepsTheSelectionWhenTheTreesArriveLate()
    {
        using var rig = new Rig();
        var r2 = rig.Id("R2");
        rig.Select(rig.Id("D1"));
        rig.Play();
        rig.Select(r2);

        Assert.True(rig.Context.Stage.Open(rig.CratePath));
        var crateTree = PlayHierarchyDiff.Full(rig.Scene);
        Assert.True(rig.Context.Stage.Close());
        Assert.Equal([r2], rig.Selection.Selected);

        rig.Store.Apply(crateTree);
        Assert.Equal([r2], rig.Selection.Selected);
        rig.Store.Apply(PlayHierarchyDiff.Full(rig.Scene));
        Assert.Equal([r2], rig.Selection.Selected);
        Assert.False(rig.Store.LostSelection);
        Assert.True(rig.ShowsPlay);
        Assert.Equal(rig.Scene.Roots.Select(rig.NameInScene), rig.Store.Document.Roots.Select(root => rig.Store.Document.EntityInfo(root).Name));

        rig.Stop();
        Assert.Equal([r2], rig.Selection.Selected);
    }

    [Fact]
    public void Stop_WhileWaitingForTheScene_Restores()
    {
        using var rig = new Rig();
        var (c1, d1) = (rig.Id("C1"), rig.Id("D1"));
        rig.Edited.FindRow(c1)!.IsExpanded = true;
        rig.Select(d1);
        rig.Play();
        rig.Select(rig.Spawn("X"));
        Assert.True(rig.Context.Stage.Open(rig.CratePath));
        rig.Store.Apply(PlayHierarchyDiff.Full(rig.Scene));
        Assert.True(rig.Context.Stage.Close());

        rig.Stop();
        Assert.False(rig.ShowsPlay);
        Assert.True(rig.Edited.FindRow(c1)!.IsExpanded);
        Assert.Equal([d1], rig.Selection.Selected);

        rig.Play();
        Assert.True(rig.ShowsPlay);
    }

    [Fact]
    public void Stop_InPrefabMode_RestoresAfterClosing()
    {
        using var rig = new Rig();
        var (c1, d1) = (rig.Id("C1"), rig.Id("D1"));
        rig.Edited.FindRow(c1)!.IsExpanded = true;
        rig.Select(d1);
        rig.Play();
        rig.Select(rig.Spawn("X"));
        Assert.True(rig.Context.Stage.Open(rig.CratePath));
        rig.Store.Apply(PlayHierarchyDiff.Full(rig.Scene));

        rig.Stop();
        Assert.False(rig.ShowsPlay);
        Assert.Contains("Crate", rig.RowNames);
        Assert.DoesNotContain("R1", rig.RowNames);
        Assert.Empty(rig.Selection.Selected);

        Assert.True(rig.Context.Stage.Close());
        Assert.False(rig.ShowsPlay);
        Assert.True(rig.Edited.FindRow(c1)!.IsExpanded);
        Assert.Equal([d1], rig.Selection.Selected);
    }

    [Fact]
    public void Play_CommitsTheNameBeingTyped()
    {
        using var rig = new Rig();
        var r2 = rig.Id("R2");
        rig.Edited.BeginRename(r2);
        rig.Edited.EditingRow!.EditingName = "Typed";
        var undoCount = rig.Undo.UndoCount;

        rig.Play();
        Assert.True(rig.ShowsPlay);
        Assert.Equal("Typed", rig.NameInScene(r2));
        Assert.Equal(undoCount + 1, rig.Undo.UndoCount);
        Assert.Null(rig.Edited.EditingRow);

        rig.Stop();
        Assert.Null(rig.View.Current.EditingRow);
    }

    [Fact]
    public void Stop_CommitsTheNameBeingTyped()
    {
        using var rig = new Rig();
        var r2 = rig.Id("R2");
        rig.Play();
        var shown = rig.View.Current;
        shown.BeginRename(r2);
        shown.EditingRow!.EditingName = "Typed";
        var undoCount = rig.Undo.UndoCount;

        rig.Stop();

        Assert.Equal("Typed", rig.NameInScene(r2));
        Assert.Equal(undoCount + 1, rig.Undo.UndoCount);
        Assert.Null(shown.EditingRow);
        Assert.Null(rig.Edited.EditingRow);
    }

    [Fact]
    public void RenameStartsInTheShownTree()
    {
        using var rig = new Rig();
        var r2 = rig.Id("R2");
        rig.Play();
        rig.Select(r2);

        rig.View.Current.Commands!.Rename.Execute(null);

        Assert.True(rig.ShowsPlay);
        Assert.Equal(r2, rig.View.Current.EditingRow?.Id);
        Assert.Null(rig.Edited.EditingRow);
    }

    [Fact]
    public void Play_DoesNotMarkPrefabInstances()
    {
        using var rig = new Rig();
        var crate = rig.Id("Crate");
        var link = rig.Scene.Find(crate)!.PrefabLink;
        Assert.NotNull(link);
        Assert.Equal(PrefabState.Root, rig.Edited.FindRow(crate)!.PrefabState);

        rig.Play();
        Assert.True(rig.ShowsPlay);
        Assert.Equal(PrefabState.None, rig.View.Current.FindRow(crate)!.PrefabState);

        rig.Stop();
        Assert.Equal(PrefabState.Root, rig.Edited.FindRow(crate)!.PrefabState);
        Assert.Same(link, rig.Scene.Find(crate)!.PrefabLink);
    }
}

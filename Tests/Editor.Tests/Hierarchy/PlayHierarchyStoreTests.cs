using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;
using Xunit.Abstractions;

namespace SDEngine.Editor.Tests;

/// <summary>再生中にランタイムが送る木を、見出しと行にする（<see cref="PlayHierarchyStore"/>）。</summary>
public sealed class PlayHierarchyStoreTests(ITestOutputHelper output)
{
    private const int Persistent = -1;
    private static readonly Lazy<SchemaDocument> Schema = new(SampleScenes.LoadSchema);

    private sealed class Rig
    {
        public Rig()
        {
            Store = new PlayHierarchyStore(Edited, Selection, Schema.Value);
            Rows = new HierarchyViewModel(Store.Document, Selection, null, Store, Edited);
        }

        public SceneDocument Edited { get; } = new();

        public SelectionService Selection { get; } = new();

        public PlayHierarchyStore Store { get; }

        public HierarchyViewModel Rows { get; }

        public List<string> Names => [.. Store.Document.Entities().Select(NameOf)];

        public List<string> RowNames => [.. Rows.VisibleRows.Select(row => row.Name)];
    }

    private static string NameOf(EntityData entity)
    {
        return new EntityInfoView(entity.FindComponent(EntityInfoView.TypeName)!).Name;
    }

    private static PlaySceneItem SceneItem(int handle, string name, bool active = false, bool loaded = true)
    {
        return new PlaySceneItem { Handle = handle, Name = name, IsActive = active, IsLoaded = loaded };
    }

    private static PlayEntityItem Item(EntityId id, string name, int index, EntityId? parent = null, int scene = 0)
    {
        return new PlayEntityItem { Id = id.ToString(), Parent = parent?.ToString() ?? "", Index = index, Scene = scene, Name = name };
    }

    private static List<(EntityId Id, EntityId? Parent, string Name)> Flatten(SceneDocument tree)
    {
        return [.. tree.Entities().Select(entity => (entity.Id, entity.Parent, NameOf(entity)))];
    }

    private static EntityData AddEntity(SceneDocument tree, string name, EntityId? parent = null, int index = int.MaxValue)
    {
        var info = ComponentData.CreateDefault(Schema.Value, EntityInfoView.TypeName);
        _ = new EntityInfoView(info) { Name = name };
        return tree.CreateEntity(EntityId.NewId(), parent, index, [info]);
    }

    [Fact]
    public void Apply_BuildsHeadersAndTree()
    {
        var rig = new Rig();
        var (a1, a2, b1, d1, d2) = (EntityId.NewId(), EntityId.NewId(), EntityId.NewId(), EntityId.NewId(), EntityId.NewId());
        rig.Store.Apply(new PlayHierarchy
        {
            Reset = true,
            Scenes = [SceneItem(0, "A", active: true), SceneItem(1, "B"), SceneItem(Persistent, "DontDestroyOnLoad")],
            Entities =
            [
                Item(a1, "a1", 0), Item(a2, "a2", 0, a1),
                Item(b1, "b1", 1, scene: 1),
                Item(d1, "d1", 2, scene: Persistent), Item(d2, "d2", 0, d1, Persistent),
            ],
        });
        rig.Rows.ExpandAll();

        Assert.True(rig.Store.IsShown);
        Assert.Equal(["A", "a1", "a2", "B", "b1", "DontDestroyOnLoad", "d1", "d2"], rig.RowNames);
        Assert.Equal([0, 0, 1, 0, 0, 0, 0, 1], rig.Rows.VisibleRows.Select(row => row.Depth));
        Assert.Equal([true, false, false, true, false, true, false, false], rig.Rows.VisibleRows.Select(row => row.IsSceneRow));
    }

    [Fact]
    public void Apply_Changes_MatchTheRuntime()
    {
        var rig = new Rig();
        var (source, _) = TestScenes.Tree("R1(C1(D1)),R2,R3(C2,C3)");
        rig.Store.Apply(PlayHierarchyDiff.Full(source));
        var before = PlayHierarchyDiff.Clone(source);
        var random = new Random(1);
        var counter = 0;
        for (var round = 0; round < 200; round++)
        {
            var operations = 1 + random.Next(5);
            for (var operation = 0; operation < operations; operation++)
            {
                var all = source.Entities().Select(entity => entity.Id).ToList();
                var pick = all.Count == 0 ? default : all[random.Next(all.Count)];
                switch (all.Count == 0 ? 0 : random.Next(5))
                {
                    case 0:
                        AddEntity(source, $"N{counter++}", all.Count > 0 && random.Next(2) == 0 ? pick : null, random.Next(4));
                        break;
                    case 1:
                        source.DestroyEntity(pick);
                        break;
                    case 2:
                        var parent = all[random.Next(all.Count)];
                        if (!IsBelow(source, parent, pick))
                        {
                            source.Reparent(pick, parent, random.Next(4));
                        }
                        break;
                    case 3:
                        source.Reparent(pick, source.Find(pick)!.Parent, random.Next(6));
                        break;
                    default:
                        source.EntityInfo(pick).Name = $"N{counter++}";
                        break;
                }
            }
            rig.Store.Apply(PlayHierarchyDiff.Between(before, source));
            Assert.Equal(Flatten(source), Flatten(rig.Store.Document));
            before = PlayHierarchyDiff.Clone(source);
        }
    }

    // parent が、child か child の子孫か。
    private static bool IsBelow(SceneDocument tree, EntityId parent, EntityId child)
    {
        for (EntityId? current = parent; current is { } id; current = tree.Find(id)!.Parent)
        {
            if (id == child)
            {
                return true;
            }
        }
        return false;
    }

    [Theory]
    [InlineData(1)]
    [InlineData(2)]
    [InlineData(3)]
    public void Diff_SendsOnlyWhatChanged(int scenario)
    {
        var (source, ids) = TestScenes.Tree("R1,R2,R3,R4,R5");
        var before = PlayHierarchyDiff.Clone(source);
        switch (scenario)
        {
            case 1:
                source.Reparent(ids["R5"], null, 0);
                break;
            case 2:
                source.DestroyEntity(ids["R1"]);
                break;
            default:
                source.Reparent(ids["R1"], null, int.MaxValue);
                break;
        }

        var diff = PlayHierarchyDiff.Between(before, source);

        if (scenario == 2)
        {
            Assert.Equal([ids["R1"].ToString()], diff.Removed);
            Assert.Empty(diff.Entities);
        }
        else
        {
            Assert.Empty(diff.Removed);
            var moved = Assert.Single(diff.Entities);
            Assert.Equal(ids[scenario == 1 ? "R5" : "R1"].ToString(), moved.Id);
            Assert.Equal(scenario == 1 ? 0 : 4, moved.Index);
        }

        // 送らない兄弟が残る場合も、同じ木になる。
        var rig = new Rig();
        rig.Store.Apply(PlayHierarchyDiff.Full(before));
        rig.Store.Apply(diff);
        Assert.Equal(Flatten(source), Flatten(rig.Store.Document));
    }

    [Fact]
    public void Apply_KeepsAChildMovedOutOfARemovedParent()
    {
        var rig = new Rig();
        var (p, c) = (EntityId.NewId(), EntityId.NewId());
        rig.Store.Apply(new PlayHierarchy { Reset = true, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(p, "P", 0), Item(c, "C", 0, p)] });

        rig.Store.Apply(new PlayHierarchy { Scenes = [PlayHierarchyDiff.Scene], Removed = [p.ToString()], Entities = [Item(c, "C", 0)] });

        Assert.Equal(["C"], rig.Names);
    }

    [Fact]
    public void Apply_WaitsForTheLastPart()
    {
        var rig = new Rig();
        var (p, c) = (EntityId.NewId(), EntityId.NewId());
        var changes = 0;
        rig.Store.Document.Changed += (_, _) => changes++;

        // 子を先に届ける。1 つずつ反映すると、親が無くて例外になる。
        rig.Store.Apply(new PlayHierarchy { Reset = true, More = true, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(p, "P", 0)] });
        Assert.Empty(rig.Names);
        Assert.False(rig.Store.IsShown);
        Assert.Equal(0, changes);

        rig.Store.Apply(new PlayHierarchy { Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(c, "C", 0, p)] });
        Assert.Equal(["P", "C"], rig.Names);
        Assert.Equal(1, changes);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void Apply_ResetInParts_ReplacesTheTree(bool hasStalePart)
    {
        var rig = new Rig();
        rig.Store.Apply(new PlayHierarchy { Reset = true, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(EntityId.NewId(), "P", 0)] });
        if (hasStalePart)
        {
            rig.Store.Apply(new PlayHierarchy { More = true, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(EntityId.NewId(), "Z", 1)] });
        }

        rig.Store.Apply(new PlayHierarchy { Reset = true, More = true, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(EntityId.NewId(), "Q", 0)] });
        rig.Store.Apply(new PlayHierarchy { Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(EntityId.NewId(), "R", 1)] });

        Assert.Equal(["Q", "R"], rig.Names);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void Stop_DropsTheWaitingParts(bool secondIsReset)
    {
        var rig = new Rig();
        using var router = new RuntimeEventRouter(new FakeRuntimeChannel(connected: true));
        var playback = new PlaybackViewModel(_ => { });
        rig.Store.Attach(router, playback);
        playback.OnPlayStateChanged(PlaybackViewModel.Playing);
        rig.Store.Apply(new PlayHierarchy { Reset = true, More = true, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(EntityId.NewId(), "P", 0)] });

        playback.OnPlayStateChanged(PlaybackViewModel.Stopped);
        Assert.False(rig.Store.IsShown);

        playback.OnPlayStateChanged(PlaybackViewModel.Playing);
        rig.Store.Apply(new PlayHierarchy { Reset = secondIsReset, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(EntityId.NewId(), "Q", 0)] });
        Assert.Equal(["Q"], rig.Names);
    }

    [Fact]
    public void Headers_ShowActiveLoadingAndUnsaved()
    {
        var rig = new Rig();
        AddEntity(rig.Edited, "Unsaved");
        Assert.True(rig.Edited.IsDirty);

        rig.Store.Apply(new PlayHierarchy
        {
            Reset = true,
            Scenes =
            [
                SceneItem(0, "A"), SceneItem(1, "B", active: true), SceneItem(2, "C", loaded: false),
                SceneItem(Persistent, "DontDestroyOnLoad"),
            ],
        });

        Assert.Equal(["A*", "B", "C (not loaded)", "DontDestroyOnLoad"], rig.RowNames);
        Assert.Equal([false, true, false, false], rig.Rows.VisibleRows.Select(row => row.IsActiveScene));
        Assert.Equal([true, true, false, true], rig.Rows.VisibleRows.Select(row => row.IsActive));

        // 読み直したシーン（番号が 0 でない）には、未保存の印を付けない。
        rig.Store.Apply(new PlayHierarchy { Scenes = [SceneItem(5, "A", active: true)] });
        Assert.Equal(["A"], rig.RowNames);
    }

    [Theory]
    [InlineData(1)]
    [InlineData(2)]
    [InlineData(3)]
    public void Apply_HeadersOnly_UpdatesTheRows(int scenario)
    {
        var rig = new Rig();
        var (a, b) = (EntityId.NewId(), EntityId.NewId());
        rig.Store.Apply(new PlayHierarchy
        {
            Reset = true,
            Scenes = [SceneItem(0, "A", active: true), SceneItem(1, "B")],
            Entities = [Item(a, "a", 0), Item(b, "b", 1, scene: 1)],
        });
        var documentChanges = 0;
        var sceneChanges = 0;
        rig.Store.Document.Changed += (_, _) => documentChanges++;
        rig.Store.ScenesChanged += () => sceneChanges++;

        switch (scenario)
        {
            case 1:
                rig.Store.Apply(new PlayHierarchy { Scenes = [SceneItem(0, "A"), SceneItem(1, "B", active: true)] });
                Assert.Equal([false, false, true, false], rig.Rows.VisibleRows.Select(row => row.IsActiveScene));
                break;
            case 2:
                rig.Store.Apply(new PlayHierarchy { Scenes = [SceneItem(0, "A", active: true), SceneItem(1, "B", loaded: false)] });
                Assert.Equal(["A", "a", "B (not loaded)", "b"], rig.RowNames);
                break;
            default:
                // B を閉じて足し直した形。根の親と位置は同じで、見出しの番号だけが変わる。
                rig.Store.Apply(new PlayHierarchy
                {
                    Scenes = [SceneItem(0, "A", active: true), SceneItem(5, "B")],
                    Entities = [Item(b, "b", 1, scene: 5)],
                });
                Assert.Equal(["A", "a", "B", "b"], rig.RowNames);
                Assert.Equal(5, rig.Store.SceneOf(b));
                break;
        }
        Assert.Equal(0, documentChanges);
        Assert.Equal(1, sceneChanges);
    }

    [Fact]
    public void Headers_FollowTheEditedDocument()
    {
        var rig = new Rig();
        rig.Store.Apply(new PlayHierarchy { Reset = true, Scenes = [SceneItem(0, "A", active: true)] });
        Assert.Equal(["A"], rig.RowNames);

        AddEntity(rig.Edited, "New");
        Assert.Equal(["A*"], rig.RowNames);

        rig.Edited.MarkSaved();
        Assert.Equal(["A"], rig.RowNames);
    }

    [Fact]
    public void Apply_IgnoresMessagesWhileStopped()
    {
        var rig = new Rig();
        using var router = new RuntimeEventRouter(new FakeRuntimeChannel(connected: true));
        var playback = new PlaybackViewModel(_ => { });
        rig.Store.Attach(router, playback);
        playback.OnPlayStateChanged(PlaybackViewModel.Playing);
        rig.Store.Apply(new PlayHierarchy { Reset = true, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(EntityId.NewId(), "P", 0)] });
        Assert.True(rig.Store.IsShown);

        playback.OnPlayStateChanged(PlaybackViewModel.Stopped);
        rig.Store.Apply(new PlayHierarchy { Reset = true, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(EntityId.NewId(), "Late", 0)] });

        Assert.False(rig.Store.IsShown);
        Assert.Empty(rig.Names);
        Assert.Empty(rig.Store.Scenes);
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void Apply_RemovesOnlyDestroyedFromTheSelection(bool removesSelected)
    {
        var rig = new Rig();
        var (x, y, z) = (EntityId.NewId(), EntityId.NewId(), EntityId.NewId());
        rig.Store.Apply(new PlayHierarchy { Reset = true, Scenes = [PlayHierarchyDiff.Scene], Entities = [Item(x, "X", 0), Item(z, "Z", 1)] });
        // Y は、まだ届いていない（作った直後の選択）。
        rig.Selection.Set([x, y], y);

        rig.Store.Apply(new PlayHierarchy { Scenes = [PlayHierarchyDiff.Scene], Removed = [(removesSelected ? x : z).ToString()] });

        Assert.Equal(removesSelected ? [y] : [x, y], rig.Selection.Selected);
        Assert.False(rig.Store.LostSelection);
        // 選択が変わらない場合も、消えた行は木から外れている。
        Assert.Equal(removesSelected ? [z] : [x], rig.Store.Document.Roots);
    }

    [Fact]
    public void Apply_TenThousandEntities_RecordsTheTime()
    {
        const int Total = 10000;
        const int PartSize = 4000;
        var items = new List<PlayEntityItem>();
        var parent = default(EntityId);
        var rootCount = 0;
        var childCount = 0;
        for (var i = 0; i < Total; i++)
        {
            var id = EntityId.NewId();
            if (i % 10 == 0)
            {
                parent = id;
                childCount = 0;
                items.Add(Item(id, $"R{i}", rootCount++));
            }
            else
            {
                items.Add(Item(id, $"E{i}", childCount++, parent));
            }
        }
        var parts = items.Chunk(PartSize).ToList();
        Assert.Equal(3, parts.Count);
        var rowCount = 0;

        var milliseconds = Measure.Milliseconds(() =>
        {
            var rig = new Rig();
            for (var part = 0; part < parts.Count; part++)
            {
                rig.Store.Apply(new PlayHierarchy
                {
                    Reset = part == 0,
                    More = part + 1 < parts.Count,
                    Scenes = [PlayHierarchyDiff.Scene],
                    Entities = parts[part],
                });
            }
            rig.Rows.ExpandAll();
            rowCount = rig.Rows.VisibleRows.Count;
        });

        Assert.Equal(Total + 1, rowCount);
        output.WriteLine($"1 万エンティティの木と行を作る時間: {milliseconds:F1} ms");
    }
}

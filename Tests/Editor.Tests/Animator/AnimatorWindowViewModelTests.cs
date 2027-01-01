using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Animator;

/// <summary>Animator のパネルの ViewModel を、一時フォルダの見本と、本物の文書、Undo、選択につないで動かす。</summary>
public sealed class AnimatorWindowViewModelTests : IDisposable
{
    private const string Hero = "Assets/Hero.controller";
    private const string Other = "Assets/Other.controller";

    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();
    private readonly AssetSelectionService _selection = new();
    private readonly OpenAssetDocuments _documents;

    public AnimatorWindowViewModelTests()
    {
        var sample = AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full());
        _files.Write(Hero, sample);
        _files.Write(Other, sample);
        _files.Write("Assets/Wood.mat");
        _documents = NewDocuments();
    }

    public void Dispose()
    {
        _files.Dispose();
    }

    private static OpenAssetDocuments NewDocuments()
    {
        return new OpenAssetDocuments(new DirtyAssetTracker(), new FakeRuntimeChannel(connected: true), null, null);
    }

    private AnimatorWindowViewModel Open(string? path = Hero)
    {
        var model = new AnimatorWindowViewModel(_documents, _undo, _selection, _files.Full, new SelectionService(), null, _ => { },
            new SceneDocument(), null, new AnimatorLiveState(new FakeRuntimeChannel(), new PlaybackViewModel(new FakeRuntimeChannel())));
        if (path is not null)
        {
            _selection.Select(path);
        }
        return model;
    }

    private static string Text(AnimatorWindowViewModel model) => AnimatorControllerSerializer.Write(model.Document!);

    private static AnimatorNodeViewModel Node(AnimatorWindowViewModel model, string name) => model.Nodes.Single(node => node.Name == name);

    private static AnimatorParameterRowViewModel Row(AnimatorWindowViewModel model, string name) =>
        model.Parameters.Single(row => row.Name == name);

    private static int TransitionCount(AnimatorWindowViewModel model)
    {
        var data = model.Document!.Data;
        return data.States.Sum(state => state.Transitions.Count) + data.AnyStateTransitions.Count + data.EntryTransitions.Count;
    }

    private static void MakeTransition(AnimatorWindowViewModel model, string from, string to)
    {
        model.SelectedNode = Node(model, from);
        model.BeginTransition();
        model.SelectedNode = Node(model, to);
    }

    [Fact]
    public void EveryOperation_IsUndoneOnce()
    {
        var model = Open();
        (string Name, Action Run)[] operations =
        [
            ("状態の追加", () => model.AddState(new GraphPosition(5, 6))),
            ("状態の名前", () => Node(model, "New State").CommitName("Run")),
            ("既定の変更", () =>
            {
                model.SelectedNode = Node(model, "Run");
                model.SetSelectedAsDefault();
            }),
            ("状態の移動", () => model.MoveNode(Node(model, "Run"), new GraphPosition(70, 80))),
            ("状態からの遷移", () => MakeTransition(model, "Idle", "Run")),
            ("Any State からの遷移", () => MakeTransition(model, "Any State", "Run")),
            ("Entry からの遷移", () => MakeTransition(model, "Entry", "Run")),
            ("遷移の削除", () =>
            {
                model.SelectedEdge = model.Edges[^1];
                model.DeleteSelected();
            }),
            ("状態の削除", () =>
            {
                model.SelectedNode = Node(model, "Run");
                model.DeleteSelected();
            }),
            ("Float の追加", () => model.AddParameter(AnimatorParameterType.Float)),
            ("Int の追加", () => model.AddParameter(AnimatorParameterType.Int)),
            ("Bool の追加", () => model.AddParameter(AnimatorParameterType.Bool)),
            ("Trigger の追加", () => model.AddParameter(AnimatorParameterType.Trigger)),
            ("パラメータの削除", () =>
            {
                model.SelectedParameter = Row(model, "New Bool");
                model.DeleteSelected();
            }),
            ("パラメータの名前", () => Row(model, "New Float").CommitName("Blend")),
            ("Float の初めの値", () => Row(model, "Blend").NumberValue = 2.5),
            ("Int の初めの値", () => Row(model, "New Int").NumberValue = 4),
            ("Trigger の初めの値", () => Row(model, "New Trigger").BoolValue = true),
            ("Entry の移動", () => model.MoveNode(Node(model, "Entry"), new GraphPosition(1, 2))),
            ("Any State の移動", () => model.MoveNode(Node(model, "Any State"), new GraphPosition(3, 4))),
            ("Exit の移動", () => model.MoveNode(Node(model, "Exit"), new GraphPosition(5, 6))),
        ];

        foreach (var (name, run) in operations)
        {
            var before = Text(model);
            var count = _undo.UndoCount;

            run();

            var after = Text(model);
            Assert.True(_undo.UndoCount == count + 1, $"{name}: 履歴が {_undo.UndoCount - count} 増えた");
            Assert.True(before != after, $"{name}: 値が変わらない");
            Assert.Equal(string.Empty, model.Message);
            _undo.Undo();
            Assert.True(before == Text(model), $"{name}: Undo 1 回で戻らない");
            _undo.Redo();
            Assert.True(after == Text(model), $"{name}: Redo で戻らない");
        }
        // 状態の削除は、その状態へ残っていた 2 つの遷移（Idle と Any State から）も、1 回で消した。見本の 4 つだけが残る。
        Assert.Equal(4, TransitionCount(model));
    }

    [Fact]
    public void RedoOfDeletingFirstState_OnlyRemovesItsNode()
    {
        var model = Open();
        var first = model.Nodes[0];
        Assert.Equal(AnimatorNodeKind.State, first.Kind);
        model.SelectedNode = first;
        model.DeleteSelected();
        _undo.Undo();
        var kept = model.Nodes.ToList();
        List<System.Collections.Specialized.NotifyCollectionChangedAction> actions = [];
        model.Nodes.CollectionChanged += (_, e) => actions.Add(e.Action);

        _undo.Redo();

        // 残る箱が Move されると、ListBox がその箱を入れ直し、フォーカスが外れる。
        Assert.Equal([System.Collections.Specialized.NotifyCollectionChangedAction.Remove], actions);
        Assert.Equal(kept.Skip(1), model.Nodes);
    }

    [Fact]
    public void NodePositions_SurviveSaveAndReload()
    {
        var model = Open();
        model.MoveNode(Node(model, "Idle"), new GraphPosition(-120.5f, 340));
        model.MoveNode(Node(model, "Entry"), new GraphPosition(10, 20));
        model.MoveNode(Node(model, "Any State"), new GraphPosition(30, 40));
        model.MoveNode(Node(model, "Exit"), new GraphPosition(900, -50));

        model.Document!.Save();
        var data = NewDocuments().OpenAnimatorController(_files.Full(Hero))!.Data;

        Assert.Equal(new GraphPosition(-120.5f, 340), data.States[0].Position);
        Assert.Equal(new GraphPosition(300, 100), data.States[1].Position);
        Assert.Equal(new GraphPosition(300, 200), data.States[2].Position);
        Assert.Equal(new GraphPosition(10, 20), data.EntryPosition);
        Assert.Equal(new GraphPosition(30, 40), data.AnyStatePosition);
        Assert.Equal(new GraphPosition(900, -50), data.ExitPosition);
    }

    [Fact]
    public void RefusedOperations_ChangeNothing()
    {
        var model = Open();
        var before = Text(model);

        model.SelectedParameter = Row(model, "Speed");
        model.DeleteSelected();
        Assert.Contains("Idle の遷移 0 の条件 0", model.Message, StringComparison.Ordinal);
        Assert.Contains("Walk Fast の Speed", model.Message, StringComparison.Ordinal);

        MakeTransition(model, "Entry", "Exit");
        Assert.Equal("Entry の遷移は Exit へ行けない", model.Message);
        MakeTransition(model, "Any State", "Exit");
        Assert.Equal("Any State の遷移は Exit へ行けない", model.Message);

        Assert.Equal(before, Text(model));
        Assert.Equal(0, _undo.UndoCount);
        Assert.Equal(4, model.Parameters.Count);
    }

    [Fact]
    public void UnchangedEdits_AreNotStacked()
    {
        var model = Open();
        var idle = Node(model, "Idle");

        idle.X = 999;
        model.MoveNode(idle, new GraphPosition(300, 0));
        idle.IsRenaming = true;
        idle.CommitName("Idle");
        Row(model, "Speed").CommitName("Speed");
        Row(model, "Speed").NumberValue = 0.5;
        model.SelectedNode = Node(model, "Walk Fast");
        model.SetSelectedAsDefault();

        Assert.Equal(0, _undo.UndoCount);
        Assert.Equal(300, idle.X);
        Assert.False(idle.IsRenaming);
    }

    [Fact]
    public void SelectingAnotherKindOfAsset_KeepsTheController()
    {
        var model = Open();
        var document = model.Document;
        Assert.NotNull(document);
        model.SelectedNode = Node(model, "Idle");
        var zoom = model.Viewport.Zoom;

        _selection.Select("Assets/Wood.mat");
        Assert.Same(document, model.Document);
        _selection.Clear();
        Assert.Same(document, model.Document);
        _selection.Select(Hero);
        Assert.Same(document, model.Document);
        Assert.Null(model.SelectedNode);
        Assert.Equal(zoom, model.Viewport.Zoom);

        _selection.Select(Other);
        Assert.NotSame(document, model.Document);
        Assert.Equal("Other.controller", model.Title);
        Assert.Null(model.SelectedNode);
    }

    [Fact]
    public void UnreadableController_ClearsThePanelWithAMessage()
    {
        _files.Write("Assets/Broken.controller", AnimatorControllerSamples.Broken());
        var model = Open();

        _selection.Select("Assets/Broken.controller");

        Assert.Null(model.Document);
        Assert.Empty(model.Nodes);
        Assert.Equal(string.Empty, model.Title);
        Assert.Equal("開けない: Assets/Broken.controller", model.Message);
    }

    [Fact]
    public void DeletingTheShownController_ClearsThePanel()
    {
        var model = Open();
        _documents.OpenAnimatorController(_files.Full(Other));

        _documents.Close(_files.Full(Other));
        Assert.NotNull(model.Document);
        Assert.Equal(6, model.Nodes.Count);

        _documents.Close(_files.Full(Hero));
        Assert.Null(model.Document);
        Assert.Empty(model.Nodes);
        Assert.Empty(model.Parameters);
        Assert.Empty(model.Edges);
        model.AddState();
        model.AddParameter(AnimatorParameterType.Float);
        Assert.Equal(0, _undo.UndoCount);
    }

    [Fact]
    public void Undo_DropsTheSelectionOfARemovedState()
    {
        var model = Open();
        model.AddState();
        model.SelectedNode = Node(model, "New State");

        _undo.Undo();

        Assert.Null(model.SelectedNode);
        model.DeleteSelected();
        model.SetSelectedAsDefault();
        Assert.Equal(0, _undo.UndoCount);
    }

    [Fact]
    public void MakeTransition_GoesToTheNextSelectedNode()
    {
        var model = Open();

        MakeTransition(model, "Idle", "Exit");
        var idle = model.Document!.Data.States[0];
        Assert.Equal(2, idle.Transitions.Count);
        Assert.Null(idle.Transitions[1].Destination);
        Assert.Equal("Idle", model.SelectedNode?.Name);
        Assert.Null(model.SelectedEdge);
        Assert.False(model.IsMakingTransition);

        model.SelectedNode = Node(model, "Any State");
        model.BeginTransition();
        model.CancelTransition();
        Assert.Equal("Any State", model.SelectedNode?.Name);
        model.SelectedNode = Node(model, "Idle");
        Assert.Equal(5, TransitionCount(model));
        Assert.Equal(1, _undo.UndoCount);

        // Exit の箱からは始まらない。
        model.SelectedNode = Node(model, "Exit");
        model.BeginTransition();
        Assert.False(model.IsMakingTransition);
    }

    [Fact]
    public void MakeTransition_ToItself()
    {
        var model = Open();
        model.SelectedNode = Node(model, "Idle");

        model.BeginTransition();
        Assert.Null(model.SelectedNode);
        Assert.True(model.IsMakingTransition);
        model.SelectedNode = Node(model, "Idle");

        var idle = model.Document!.Data.States[0];
        Assert.Equal(101, idle.Transitions[1].Destination);
        Assert.Equal("Idle", model.SelectedNode?.Name);
        Assert.False(model.IsMakingTransition);
    }

    [Fact]
    public void MakeTransition_CanPickAnotherNodeAfterARefusal()
    {
        var model = Open();

        model.SelectedNode = Node(model, "Idle");
        model.BeginTransition();
        model.SelectedNode = Node(model, "Any State");
        Assert.NotEqual(string.Empty, model.Message);
        Assert.Null(model.SelectedNode);
        Assert.True(model.IsMakingTransition);
        model.SelectedNode = Node(model, "Walk Fast");
        Assert.Equal(5, TransitionCount(model));
        Assert.Equal(1, _undo.UndoCount);
        Assert.Equal(string.Empty, model.Message);

        foreach (var (from, refused) in new[] { ("Any State", "Exit"), ("Idle", "Entry") })
        {
            MakeTransition(model, from, refused);
            Assert.NotEqual(string.Empty, model.Message);
            Assert.Equal(from, model.SelectedNode?.Name);
            Assert.False(model.IsMakingTransition);
            model.SelectedNode = Node(model, from == "Idle" ? "Walk Fast" : "Idle");
            Assert.Equal(5, TransitionCount(model));
            Assert.Equal(1, _undo.UndoCount);
        }
    }

    [Fact]
    public void AddingWhileMakingATransition()
    {
        var model = Open();

        model.SelectedNode = Node(model, "Idle");
        model.BeginTransition();
        model.AddState();
        Assert.Equal(4, model.Document!.Data.States.Count);
        Assert.False(model.IsMakingTransition);
        Assert.Equal("Idle", model.SelectedNode?.Name);
        model.SelectedNode = Node(model, "Walk Fast");
        Assert.Equal(4, TransitionCount(model));

        model.SelectedNode = Node(model, "Idle");
        model.BeginTransition();
        model.AddParameter(AnimatorParameterType.Float);
        Assert.True(model.IsMakingTransition);
        Assert.True(Row(model, "New Float").IsRenaming);
        model.SelectedNode = Node(model, "Walk Fast");
        var idle = model.Document.Data.States[0];
        Assert.Equal([102L, 102L], idle.Transitions.Select(transition => transition.Destination ?? 0));
        Assert.False(model.IsMakingTransition);
    }

    [Fact]
    public void MakeTransition_IsCanceledWhenItsStartIsGone()
    {
        var model = Open();

        model.AddState();
        model.SelectedNode = Node(model, "New State");
        model.BeginTransition();
        _undo.Undo();
        Assert.False(model.IsMakingTransition);
        model.SelectedNode = Node(model, "Idle");
        Assert.Equal(4, TransitionCount(model));

        model.BeginTransition();
        _selection.Select(Other);
        Assert.False(model.IsMakingTransition);
        model.SelectedNode = Node(model, "Walk Fast");
        Assert.Equal(4, TransitionCount(model));

        model.SelectedNode = Node(model, "Idle");
        model.BeginTransition();
        var edge = model.Edges.Single(other => other.FileId == 203);
        model.SelectedEdge = edge;
        Assert.False(model.IsMakingTransition);
        Assert.Same(edge, model.SelectedEdge);
        Assert.Null(model.SelectedNode);
        Assert.Equal(4, TransitionCount(model));
        Assert.Equal(0, _undo.UndoCount);
    }

    [Fact]
    public void SelectionIsExclusive_AndDeleteRemovesOnlyIt()
    {
        var model = Open();
        model.AddParameter(AnimatorParameterType.Bool);
        var added = Row(model, "New Bool");
        Assert.Same(added, model.SelectedParameter);

        model.SelectedNode = Node(model, "Idle");
        Assert.Null(model.SelectedParameter);
        Assert.Null(model.SelectedEdge);
        model.DeleteSelected();
        Assert.Equal(["Walk Fast", "Empty"], model.Document!.Data.States.Select(state => state.Name));
        Assert.Contains(added, model.Parameters);

        model.SelectedNode = Node(model, "Empty");
        model.SelectedEdge = model.Edges.Single(edge => edge.FileId == 203);
        Assert.Null(model.SelectedNode);
        model.SelectedParameter = added;
        Assert.Null(model.SelectedEdge);
        Assert.Null(model.SelectedNode);
        model.SelectedParameter = null;
        model.SelectedParameter = added;
        model.DeleteSelected();

        Assert.DoesNotContain(added, model.Parameters);
        Assert.Null(model.SelectedParameter);
        Assert.Equal(2, model.Document.Data.States.Count);
        Assert.Single(model.Document.Data.AnyStateTransitions);
    }

    [Fact]
    public void DeletingAFixedNode_DoesNothing()
    {
        var model = Open();
        var before = Text(model);

        foreach (var name in new[] { "Entry", "Any State", "Exit" })
        {
            model.SelectedNode = Node(model, name);
            model.DeleteSelected();
            Node(model, name).IsRenaming = true;
            Assert.False(Node(model, name).IsRenaming);
        }
        model.SelectedNode = null;
        model.DeleteSelected();

        Assert.Equal(before, Text(model));
        Assert.Equal(0, _undo.UndoCount);
        Assert.Equal(string.Empty, model.Message);
    }

    [Fact]
    public void AlreadySelectedController_IsShownByTheConstructor()
    {
        _selection.Select(Hero);
        Assert.NotEqual(_files.Root, Directory.GetCurrentDirectory());

        var model = Open(null);

        Assert.NotNull(model.Document);
        Assert.Equal("Hero.controller", model.Title);
        Assert.Equal(6, model.Nodes.Count);
    }

    [Fact]
    public void ParameterValues_AreCommittedOrRefused()
    {
        var model = Open();
        var speed = Row(model, "Speed");
        var count = Row(model, "Count");

        speed.NumberValue = 1.5;
        count.NumberValue = 2.7;
        Assert.Equal(1, _undo.UndoCount);
        count.NumberValue = 7.9;
        Row(model, "Grounded").BoolValue = false;
        Row(model, "Jump").BoolValue = true;
        Assert.Equal(1.5f, model.Document!.Data.Parameters[0].DefaultFloat);
        Assert.Equal(7, model.Document.Data.Parameters[1].DefaultInt);
        Assert.False(model.Document.Data.Parameters[2].DefaultBool);
        Assert.True(model.Document.Data.Parameters[3].DefaultBool);
        Assert.Equal(4, _undo.UndoCount);
        count.NumberValue = -1.5;
        Assert.Equal(-1, count.NumberValue);
        Assert.Equal(5, _undo.UndoCount);

        // 種類に合わない欄に書いても、何もしない。
        speed.BoolValue = true;
        Row(model, "Jump").NumberValue = 3;
        Assert.Equal(5, _undo.UndoCount);

        var before = Text(model);
        var notified = 0;
        speed.PropertyChanged += (_, e) => notified += e.PropertyName == nameof(speed.NumberValue) ? 1 : 0;
        count.PropertyChanged += (_, e) => notified += e.PropertyName == nameof(count.NumberValue) ? 1 : 0;
        foreach (var (row, value) in new[] { (speed, double.NaN), (count, 3e9), (count, double.NaN) })
        {
            var expected = notified + 1;
            row.NumberValue = value;
            Assert.NotEqual(string.Empty, model.Message);
            Assert.Equal(expected, notified);
        }
        Assert.Equal(before, Text(model));
        Assert.Equal(5, _undo.UndoCount);
    }

    [Fact]
    public void Changes_KeepTheSameNodesAndRows()
    {
        var model = Open();
        var nodes = model.Nodes.ToList();
        var rows = model.Parameters.ToList();
        var idle = Node(model, "Idle");
        model.SelectedNode = idle;
        (Action Run, Action Check)[] edits =
        [
            (() => model.MoveNode(idle, new GraphPosition(7, 8)), () => Assert.Equal(7, idle.X)),
            (() => idle.CommitName("Rest"), () => Assert.Equal("Rest", idle.Name)),
            (() => rows[0].NumberValue = 3, () => Assert.Equal(3, rows[0].NumberValue)),
            (() => rows[1].CommitName("Steps"), () => Assert.Equal("Steps", rows[1].Name)),
        ];

        foreach (var (run, check) in edits)
        {
            var count = _undo.UndoCount;
            run();
            check();
            Assert.Equal(count + 1, _undo.UndoCount);
            AssertSame();
            _undo.Undo();
            AssertSame();
        }
        Assert.Equal((300, "Idle", 0.5, "Count"), (idle.X, idle.Name, rows[0].NumberValue, rows[1].Name));

        model.AddParameter(AnimatorParameterType.Float);
        Assert.Equal(rows, model.Parameters.Take(4));
        Assert.Equal(5, model.Parameters.Count);
        model.SelectedNode = Node(model, "Walk Fast");
        model.DeleteSelected();
        Assert.Equal(nodes.Where(node => node.Name != "Walk Fast"), model.Nodes);
        Assert.All(model.Nodes.Zip(nodes.Where(node => node.Name != "Walk Fast")), pair => Assert.Same(pair.Second, pair.First));

        _selection.Select(Other);
        Assert.Equal(6, model.Nodes.Count);
        Assert.All(model.Nodes, node => Assert.DoesNotContain(node, nodes));
        Assert.All(model.Parameters, row => Assert.DoesNotContain(row, rows));

        void AssertSame()
        {
            Assert.Equal(nodes.Count, model.Nodes.Count);
            Assert.All(model.Nodes.Zip(nodes), pair => Assert.Same(pair.Second, pair.First));
            Assert.All(model.Parameters.Zip(rows), pair => Assert.Same(pair.Second, pair.First));
            Assert.Same(idle, model.SelectedNode);
        }
    }

    [Fact]
    public void DefaultNames_DoNotCollide()
    {
        var model = Open();
        model.Viewport.SetSize(800, 400);
        var idle = Node(model, "Idle");
        model.SelectedNode = idle;

        model.AddState();
        model.AddState();
        model.AddState(new GraphPosition(10, 20));

        var added = model.Document!.Data.States.Skip(3).ToList();
        Assert.Equal(["New State", "New State 0", "New State 1"], added.Select(state => state.Name));
        Assert.Equal([new GraphPosition(335, 120), new GraphPosition(335, 120), new GraphPosition(10, 20)], added.Select(state => state.Position));
        Assert.Same(idle, model.SelectedNode);
        Assert.All(model.Nodes, node => Assert.False(node.IsRenaming));
        Assert.Equal(3, _undo.UndoCount);

        model.AddParameter(AnimatorParameterType.Float);
        var first = model.SelectedParameter!;
        Assert.Equal("New Float", first.Name);
        Assert.True(first.IsRenaming);
        Assert.Null(model.SelectedNode);
        first.CommitName("Typed");
        model.AddParameter(AnimatorParameterType.Float);
        var second = model.SelectedParameter!;
        second.CommitName("New Float");
        Assert.Equal(["Typed", "New Float"], model.Parameters.Skip(4).Select(row => row.Name));
        Assert.False(second.IsRenaming);
        Assert.Equal(6, _undo.UndoCount);

        _undo.Undo();
        Assert.Equal(["Typed"], model.Parameters.Skip(4).Select(row => row.Name));
        _undo.Undo();
        Assert.Equal(["New Float"], model.Parameters.Skip(4).Select(row => row.Name));
        _undo.Undo();
        Assert.Equal(4, model.Parameters.Count);
    }

    [Fact]
    public void RenamingAState_AvoidsTheSameName()
    {
        var model = Open();
        var walk = Node(model, "Walk Fast");

        walk.CommitName("Idle");
        Assert.Equal("Idle 0", walk.Name);
        Assert.Equal(1, _undo.UndoCount);
        walk.CommitName(string.Empty);
        Assert.Equal("Idle 0", walk.Name);
        Assert.Equal(1, _undo.UndoCount);
        Assert.Equal(string.Empty, model.Message);
    }

    [Fact]
    public void RenamingToAnExistingParameter_AddsANumber()
    {
        var model = Open();

        Row(model, "Count").CommitName("Jump");

        var data = model.Document!.Data;
        Assert.Equal(["Speed", "Jump 0", "Grounded", "Jump"], data.Parameters.Select(parameter => parameter.Name));
        Assert.Equal("Jump", data.AnyStateTransitions[0].Conditions[0].Parameter);
        Assert.Equal("Jump 0", data.States[0].Transitions[0].Conditions[1].Parameter);
        Assert.Equal(1, _undo.UndoCount);
        Assert.Equal(string.Empty, model.Message);
    }

    [Fact]
    public void DanglingStates_AreShownWithoutChangingTheFile()
    {
        var sample = AnimatorControllerSamples.Full();
        AnimatorControllerCommands.Set(sample, "Dangle", data => data with
        {
            States =
            [
                data.States[0] with { Transitions = [data.States[0].Transitions[0] with { Destination = 999 }] }, data.States[1], data.States[2],
            ],
            EntryTransitions = [data.EntryTransitions[0] with { Destination = 999 }],
            DefaultState = 999,
        }).Do();
        var text = AnimatorControllerSerializer.Write(sample);
        _files.Write("Assets/Dangling.controller", text);

        var model = Open("Assets/Dangling.controller");

        // 行き先の状態が無い遷移は、点の無い矢印で返る。描かれるのは、点のあるものだけ。
        Assert.Equal([202L, 203L], model.Edges.Where(edge => edge.Points.Count > 0).Select(edge => edge.FileId));
        Assert.DoesNotContain(model.Nodes, node => node.IsDefault);
        Assert.False(model.Document!.IsDirty);
        Assert.Equal(
            text.Replace("m_Name: editor_sample", "m_Name: Dangling", StringComparison.Ordinal), Text(model));
    }
    [Fact]
    public void DuplicatedParameterNames_AreEditedAndUndone()
    {
        var text = AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full())
            .Replace("  - m_Name: Count\n", "  - m_Name: Speed\n", StringComparison.Ordinal);
        _files.Write("Assets/Twice.controller", text);
        var model = Open("Assets/Twice.controller");
        var rows = model.Parameters.ToList();
        Assert.Equal(["Speed", "Speed", "Grounded", "Jump"], rows.Select(row => row.Name));

        model.AddState();
        Assert.Equal(rows, model.Parameters);
        _undo.Undo();
        Assert.Equal(rows, model.Parameters);
        model.AddParameter(AnimatorParameterType.Float);
        Assert.Equal(rows, model.Parameters.Take(4));
        Assert.Equal(5, model.Parameters.Count);
        _undo.Undo();

        Assert.Equal(rows, model.Parameters);
        Assert.Equal(2, rows.Distinct().Count(row => row.Name == "Speed"));
        Assert.Equal(text.Replace("m_Name: editor_sample", "m_Name: Twice", StringComparison.Ordinal), Text(model));
    }

    [Fact]
    public void StateListedTwice_IsShownWithoutAnError()
    {
        const string Child = "  - serializedVersion: 1\n    m_State: {fileID: 101}\n    m_Position: {x: 300, y: 0, z: 0}\n";
        var text = AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full()).Replace(Child, Child + Child, StringComparison.Ordinal);
        _files.Write("Assets/Twice.controller", text);

        var model = Open("Assets/Twice.controller");

        Assert.Equal(4, model.Document!.Data.States.Count);
        Assert.Equal(["Idle", "Idle", "Walk Fast", "Empty", "Entry", "Any State", "Exit"], model.Nodes.Select(node => node.Name));
        Assert.Equal(7, model.Nodes.Distinct().Count());
        var nodes = model.Nodes.ToList();
        model.AddParameter(AnimatorParameterType.Bool);
        _undo.Undo();
        Assert.Equal(nodes, model.Nodes);

        _selection.Select(Hero);
        Assert.Equal(6, model.Nodes.Count);
    }
}

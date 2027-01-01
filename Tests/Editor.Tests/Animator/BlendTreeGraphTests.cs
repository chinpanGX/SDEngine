using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Animator;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.Inspector;
using Xunit;
using static SDEngine.Editor.Tests.BlendTreeSamples;

namespace SDEngine.Editor.Tests.Animator;

/// <summary>木の図。本物の Inspector と、Animator のパネルの ViewModel をつなぐ。</summary>
public sealed class BlendTreeGraphTests : IDisposable
{
    private const string Sample = "Assets/blend_tree_sample.controller";
    private const string Other = "Assets/Other.controller";
    private const string SampleGuid = "11111111111111111111111111111111";

    private readonly AssetProject _files = new();
    private readonly AssetSelectionService _assets = new();
    private readonly FakeRuntimeChannel _channel = new(connected: true);
    private readonly PlaybackViewModel _playback;
    private readonly AnimatorLiveState _live;
    private readonly SceneDocument _scene;
    private readonly SelectionService _entities;
    private readonly UndoStack _undo;
    private readonly EntityData _entity;
    private readonly InspectorViewModel _inspector;
    private readonly AnimatorWindowViewModel _window;

    public BlendTreeGraphTests()
    {
        _files.Write(Sample, AnimatorControllerSerializer.Write(BlendTreeSamples.Sample()));
        _files.Write(Other, AnimatorControllerSerializer.Write(BlendTreeSamples.Sample()));
        (_scene, _entities, _undo, var schema) = InspectorFixture.Create();
        var animator = new ComponentData("Animator");
        animator.Set("controller", new JsonObject { ["guid"] = SampleGuid, ["fileID"] = 9100000 });
        _entity = _scene.CreateEntity(EntityId.NewId(), null, int.MaxValue,
            [SampleScenes.Info(schema, "Hero"), ComponentData.CreateDefault(schema, "Transform"), animator]);
        _playback = new PlaybackViewModel(_channel);
        _live = new AnimatorLiveState(_channel, _playback);
        _inspector = new InspectorViewModel(_scene, _entities, _undo, schema, materials: new MaterialStore(_files.Root), assetSelection: _assets);
        _window = NewWindow();
        _assets.Select(Sample);
    }

    private BlendTreeGraphViewModel Graph => _window.BlendTree;

    private BlendTreeInspectorViewModel TreeInspector => Assert.IsType<BlendTreeInspectorViewModel>(_inspector.AssetView);

    private string Text => AnimatorControllerSerializer.Write(_window.Document!);

    public void Dispose()
    {
        _window.Dispose();
        _inspector.Dispose();
        _live.Dispose();
        _files.Dispose();
    }

    private AnimatorWindowViewModel NewWindow()
    {
        var documents = new OpenAssetDocuments(new DirtyAssetTracker(), _channel, null, null);
        return new AnimatorWindowViewModel(documents, _undo, _assets, _files.Full, _entities, null, _inspector.ShowAnimatorSelection,
            _scene, guid => guid == SampleGuid ? Sample : null, _live);
    }

    private BlendTreeNode Box(long parent, int child) => Graph.Nodes.Single(node => node.Parent == parent && node.Child == child);

    private BlendTreeNode TreeBox(long tree) => Graph.Nodes.Single(node => node.IsTree && node.Tree == tree);

    private static AnimatorNodeViewModel State(AnimatorWindowViewModel window, string name) => window.Nodes.Single(node => node.Name == name);

    private void AssertUndoneOnce(Action run)
    {
        var (before, count) = (Text, _undo.UndoCount);
        run();
        Assert.NotEqual(before, Text);
        Assert.Equal(count + 1, _undo.UndoCount);
        _undo.Undo();
        Assert.Equal(before, Text);
    }

    [Fact]
    public void Graph_ShowsNestedTrees()
    {
        _window.OpenBlendTree(Move);
        Assert.Equal(
            [(Outer, true), (Outer, false), (Inner, true), (Inner, false), (Inner, false), (Outer, false)],
            Graph.Nodes.Select(node => (node.Tree, node.IsTree)));
        Assert.Equal(
            ["Move Tree", AnimatorControllerSamples.IdleGuid, "Turn Tree", AnimatorControllerSamples.WalkGuid, "None", AnimatorControllerSamples.WalkGuid],
            Graph.Nodes.Select(node => node.Name));
        Assert.Equal([(0, 90), (260, 0), (260, 90), (520, 60), (520, 120), (260, 180)], Graph.Nodes.Select(node => (node.X, node.Y)));
        Assert.Equal(
            [Line(200, 110, 260, 20), Line(200, 110, 260, 110), Line(460, 110, 520, 80), Line(460, 110, 520, 140), Line(200, 110, 260, 200)],
            Graph.Lines);

        for (var i = 0; i < 2; i++)
        {
            Graph.SelectedNode = Box(Inner, 0);
            Graph.DeleteSelected();
        }
        Assert.Equal([(0, 60), (260, 0), (260, 60), (260, 120)], Graph.Nodes.Select(node => (node.X, node.Y)));

        static BlendTreeLine Line(float x1, float y1, float x2, float y2) => new(new GraphPosition(x1, y1), new GraphPosition(x2, y2));
    }

    [Fact]
    public void Graph_StopsAtATreeOnItsOwnPath()
    {
        _files.Write(Other, AnimatorControllerSerializer.Write(BlendTreeSamples.Sample())
            .Replace("m_Motion: {fileID: 502}", "m_Motion: {fileID: 501}", StringComparison.Ordinal));
        _assets.Select(Other);
        _window.OpenBlendTree(Move);
        Assert.Equal(4, Graph.Nodes.Count);
        Assert.True(Graph.Nodes[2].IsTree);
    }

    [Theory]
    [InlineData(true, 1 + (5 * 5))]
    [InlineData(false, 1 + (15 * 2))]
    public void Graph_OpensEachTreeOnce(bool isCyclic, int count)
    {
        _files.Write(Other, AnimatorControllerSerializer.Write(BlendTreeSamples.Document(isCyclic ? Cyclic() : Doubling())));
        _assets.Select(Other);
        _window.OpenBlendTree(Move);
        Assert.Equal(count, Graph.Nodes.Count);
    }

    [Theory]
    [InlineData(PlaybackViewModel.Stopped)]
    [InlineData(PlaybackViewModel.Playing)]
    [InlineData(PlaybackViewModel.Paused)]
    public void CreateWithoutAFloat_WhilePlaying(string state)
    {
        foreach (var hasFloat in new[] { false, true })
        {
            foreach (var fromGraph in new[] { false, true })
            {
                var data = Data();
                _files.Write(Other, AnimatorControllerSerializer.Write(new AnimatorControllerDocument(
                    Other, data with { Parameters = hasFloat ? [data.Parameters[0]] : [], States = [data.States[0]], BlendTrees = [] }, 401)));
                using var window = NewWindow();
                _assets.Select(Other);
                _playback.OnPlayStateChanged(state);
                Assert.Equal(state == PlaybackViewModel.Stopped, window.CanAddParameter);
                var (before, count) = (AnimatorControllerSerializer.Write(window.Document!), _undo.UndoCount);

                window.SelectedNode = State(window, "Idle");
                if (fromGraph)
                {
                    window.CreateBlendTreeInSelected();
                }
                else
                {
                    Assert.IsType<AnimatorStateInspectorViewModel>(_inspector.AssetView).CreateBlendTree();
                }

                AssertCreated();
                Assert.Equal(state == PlaybackViewModel.Stopped, window.CanAddParameter);
                _playback.OnPlayStateChanged(PlaybackViewModel.Stopped);
                AssertCreated();
                Assert.Equal(count + 1, _undo.UndoCount);
                _undo.Undo();
                Assert.Equal(before, AnimatorControllerSerializer.Write(window.Document!));
                _assets.Clear();

                void AssertCreated()
                {
                    var written = window.Document!.Data;
                    var tree = Assert.Single(written.BlendTrees);
                    Assert.Equal(Local(tree.FileId), written.States[0].Motion);
                    Assert.True(window.BlendTree.IsOpen);
                    Assert.Equal(hasFloat ? "Speed" : "Blend", tree.ParameterX);
                    var parameter = Assert.Single(written.Parameters);
                    Assert.Equal((hasFloat ? "Speed" : "Blend", AnimatorParameterType.Float), (parameter.Name, parameter.Type));
                    Assert.Equal(hasFloat ? 0.5f : 0, parameter.DefaultFloat);
                }
            }
        }
    }

    [Fact]
    public void LiveValues_KeepTheGraphOpen()
    {
        _entities.Set([_entity.Id], _entity.Id);
        _window.IsVisible = true;
        _playback.OnPlayStateChanged(PlaybackViewModel.Playing);
        _live.Receive(Live(Idle, 0));
        Assert.True(State(_window, "Idle").IsActive);
        _window.OpenBlendTree(Move);
        Assert.Equal(Outer, Graph.SelectedNode?.Tree);

        _live.Receive(Live(Idle, Move));
        _live.Receive(Live(Move, 0));
        Graph.AddMotion();
        _live.Receive(Live(Move, 0) with { CurrentProgress = 0.5f });
        Assert.True(State(_window, "Move").IsActive);
        Assert.True(Graph.IsOpen);
        Assert.Equal(7, Graph.Nodes.Count);
        Assert.Equal(Outer, Graph.SelectedNode?.Tree);
        _playback.OnPlayStateChanged(PlaybackViewModel.Stopped);
        Assert.True(Graph.IsOpen);

        AnimatorStateChanged Live(long current, long next)
        {
            return new AnimatorStateChanged { Entity = _entity.Id.ToString(), Controller = SampleGuid, CurrentState = current, NextState = next };
        }
    }

    [Fact]
    public void EditingInTheInspector_KeepsTheGraphSelection()
    {
        // しきい値の並べ直し。
        Start();
        Graph.SelectedNode = Box(Outer, 0);
        Assert.Equal(0, TreeInspector.SelectedChild?.Index);
        TreeInspector.Children[0].Threshold = 5;
        Assert.Equal((Outer, 2), (Graph.SelectedNode!.Parent, Graph.SelectedNode.Child));
        Assert.Equal(2, TreeInspector.SelectedChild?.Index);
        Graph.DeleteSelected();
        Assert.Equal([Local(Inner), WalkClip], BlendTreeEdit.Find(_window.Document!.Data, Outer).Children.Select(child => child.Motion));

        // 下へ。
        Start();
        Graph.SelectedNode = Box(Outer, 0);
        TreeInspector.Children[0].MoveDownCommand.Execute(null);
        Assert.Equal((Outer, 1), (Graph.SelectedNode!.Parent, Graph.SelectedNode.Child));
        Assert.Equal(1, TreeInspector.SelectedChild?.Index);

        // 消す。
        Start();
        Graph.SelectedNode = Box(Outer, 0);
        TreeInspector.Children[0].RemoveCommand.Execute(null);
        Assert.Null(TreeInspector.SelectedChild);
        Assert.Equal(TreeBox(Outer), Graph.SelectedNode);

        // 木の行。
        Start();
        var inspector = TreeInspector;
        inspector.SelectedChild = inspector.Children[1];
        inspector.Children[1].Threshold = 5;
        Assert.Equal(TreeBox(Outer), Graph.SelectedNode);
        Assert.Same(inspector, TreeInspector);
        Assert.Equal(2, inspector.SelectedChild?.Index);

        void Start()
        {
            while (_undo.UndoCount > 0)
            {
                _undo.Undo();
            }
            _window.CloseBlendTree();
            _window.OpenBlendTree(Move);
        }
    }

    // 同じ木を 2 か所から指す形は、手で書いたファイルなど、読み込んだファイルにだけある。
    [Fact]
    public void EditingInTheInspector_KeepsTheSecondBoxOfASharedTree()
    {
        var data = BlendTreeSamples.Data();
        var outer = BlendTreeEdit.Find(data, Outer);
        var shared = outer with { Children = [outer.Children[0] with { Motion = Local(Inner) }, .. outer.Children.Skip(1)] };
        _files.Write(Other, AnimatorControllerSerializer.Write(BlendTreeSamples.Document(data with { BlendTrees = [shared, data.BlendTrees[1]] })));
        _assets.Select(Other);
        _window.OpenBlendTree(Move);

        Graph.SelectedNode = Box(Outer, 1);
        TreeInspector.Children[0].RemoveCommand.Execute(null);
        Assert.Equal(Box(Outer, 1), Graph.SelectedNode);
        Graph.DeleteSelected();
        Assert.Equal([Local(Inner), WalkClip], BlendTreeEdit.Find(_window.Document!.Data, Outer).Children.Select(child => child.Motion));
        Assert.Equal([0, 1], BlendTreeEdit.Find(_window.Document.Data, Outer).Children.Select(child => child.Threshold));
    }

    [Fact]
    public void ParameterAndTreeSelection_AreExclusive()
    {
        _window.OpenBlendTree(Move);
        Graph.SelectedNode = Box(Outer, 0);
        _window.SelectedParameter = _window.Parameters.Single(row => row.Name == "Turn");
        Assert.Null(Graph.SelectedNode);
        Assert.Null(_inspector.AssetView);
        Assert.True(Graph.IsOpen);
        var count = _undo.UndoCount;
        Graph.DeleteSelected();
        Graph.AddMotion();
        Graph.AddBlendTree();
        Assert.Equal(count, _undo.UndoCount);

        Graph.SelectedNode = TreeBox(Inner);
        Assert.Null(_window.SelectedParameter);
        Assert.Equal("Turn Tree", TreeInspector.Name);
    }

    [Fact]
    public void OpenAndClose_ChangeTheInspector()
    {
        _window.SelectedNode = State(_window, "Move");
        Assert.IsType<AnimatorStateInspectorViewModel>(_inspector.AssetView).OpenBlendTree();
        Assert.Null(_window.SelectedNode);
        Assert.Equal("Move", Graph.StateName);
        Assert.Equal("Move Tree", TreeInspector.Name);
        Assert.Null(TreeInspector.SelectedChild);
        Graph.SelectedNode = Box(Outer, 2);
        Assert.Equal(("Move Tree", 2), (TreeInspector.Name, TreeInspector.SelectedChild!.Index));
        Graph.SelectedNode = TreeBox(Inner);
        Assert.Equal("Turn Tree", TreeInspector.Name);
        _window.CloseBlendTree();
        Assert.False(Graph.IsOpen);
        Assert.Equal("Move", Assert.IsType<AnimatorStateInspectorViewModel>(_inspector.AssetView).Name);
        Assert.Same(State(_window, "Move"), _window.SelectedNode);
    }

    [Fact]
    public void Graph_ClosesWhenTheTreeIsGone()
    {
        _window.OpenBlendTree(Idle);
        Assert.False(Graph.IsOpen);

        _window.SelectedNode = State(_window, "Idle");
        _window.CreateBlendTreeInSelected();
        Assert.True(Graph.IsOpen);
        _undo.Undo();
        Assert.False(Graph.IsOpen);
        Assert.Equal("Idle", Assert.IsType<AnimatorStateInspectorViewModel>(_inspector.AssetView).Name);

        _window.OpenBlendTree(Move);
        _undo.Execute(AnimatorControllerCommands.Set(_window.Document!, "Test", data => AnimatorControllerEdit.RemoveState(data, Move)));
        Assert.False(Graph.IsOpen);
        Assert.Null(_window.SelectedNode);
        Assert.Null(_inspector.AssetView);
        _undo.Undo();

        _window.OpenBlendTree(Move);
        _assets.Select(Other);
        Assert.False(Graph.IsOpen);
        Assert.Empty(Graph.Nodes);
    }

    [Fact]
    public void GraphOperations_AreUndoneOnce()
    {
        _window.OpenBlendTree(Move);
        AssertUndoneOnce(Graph.AddMotion);
        AssertUndoneOnce(Graph.AddBlendTree);
        Graph.SelectedNode = Box(Inner, 1);
        AssertUndoneOnce(Graph.AddMotion);
        AssertUndoneOnce(Graph.DeleteSelected);
        Assert.Equal(TreeBox(Inner), Graph.SelectedNode);

        Graph.SelectedNode = TreeBox(Outer);
        var count = _undo.UndoCount;
        Graph.DeleteSelected();
        Assert.Equal(count, _undo.UndoCount);
    }

    [Fact]
    public void SelectingAnEntity_ClearsTheTreeSelection()
    {
        _window.OpenBlendTree(Move);
        _entities.Set([_entity.Id], _entity.Id);
        Assert.Null(Graph.SelectedNode);
        Assert.True(Graph.IsOpen);
        Assert.NotNull(_inspector.Header);
        Graph.SelectedNode = TreeBox(Inner);
        Assert.Empty(_entities.Selected);
        Assert.Equal("Turn Tree", TreeInspector.Name);
    }

    [Fact]
    public void Nodes_StayWhenNothingInTheGraphChanges()
    {
        _window.OpenBlendTree(Move);
        List<string?> changed = [];
        ((INotifyPropertyChanged)Graph).PropertyChanged += (_, e) => changed.Add(e.PropertyName);
        TreeInspector.Children[0].Speed = 3;
        Assert.DoesNotContain(nameof(Graph.Nodes), changed);
    }
}

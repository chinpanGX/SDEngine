using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Animator;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.Inspector;
using Xunit;

namespace SDEngine.Editor.Tests.Animator;

/// <summary>図、エンティティ、アセットの選択の入れ替わり。本物の Inspector と Animator のパネルの ViewModel をつなぐ。</summary>
public sealed class AnimatorSelectionTests : IDisposable
{
    private const string Hero = "Assets/Hero.controller";
    private const string Other = "Assets/Other.controller";
    private const string Wood = "Assets/Wood.mat";

    private readonly AssetProject _files = new();
    private readonly AssetSelectionService _assets = new();
    private readonly SelectionService _entities;
    private readonly UndoStack _undo;
    private readonly EntityData _entity;
    private readonly InspectorViewModel _inspector;
    private readonly AnimatorWindowViewModel _window;

    public AnimatorSelectionTests()
    {
        WriteController(Hero, AnimatorInspectorFixture.Sample());
        WriteController(Other, AnimatorInspectorFixture.Sample());
        _files.Write(Wood, RepoFile.Read("Tests/Data/Inspector/Floor_Lit.mat"));
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        (_entities, _undo) = (selection, undo);
        _entity = scene.CreateEntity("Cube");
        _inspector = new InspectorViewModel(scene, selection, undo, schema, materials: new MaterialStore(_files.Root), assetSelection: _assets);
        var documents = new OpenAssetDocuments(new DirtyAssetTracker(), new FakeRuntimeChannel(connected: true), null, null);
        _window = new AnimatorWindowViewModel(documents, undo, _assets, _files.Full, selection, null, _inspector.ShowAnimatorSelection,
            new SceneDocument(), null, new AnimatorLiveState(new FakeRuntimeChannel(), new PlaybackViewModel(new FakeRuntimeChannel())));
        _assets.Select(Hero);
    }

    public void Dispose()
    {
        _window.Dispose();
        _inspector.Dispose();
        _files.Dispose();
    }

    private void WriteController(string path, AnimatorControllerData data)
    {
        _files.Write(path, AnimatorControllerSerializer.Write(new AnimatorControllerDocument(path, data)));
    }

    private AnimatorNodeViewModel Node(string name) => _window.Nodes.Single(node => node.Name == name);

    private T Shown<T>()
    {
        Assert.Empty(_entities.Selected);
        Assert.Null(_assets.Path);
        return Assert.IsType<T>(_inspector.AssetView);
    }

    private void AssertNoGraphSelection()
    {
        Assert.Null(_window.SelectedNode);
        Assert.Null(_window.SelectedEdge);
        Assert.Null(_inspector.AssetView);
    }

    [Fact]
    public void GraphSelection_ReplacesEntityAndAssetSelection()
    {
        _entities.Set([_entity.Id], _entity.Id);
        Assert.NotNull(_inspector.Header);
        AssertNoGraphSelection();

        _window.SelectedNode = Node("Idle");
        Assert.Equal("Idle", Shown<AnimatorStateInspectorViewModel>().Name);
        Assert.Null(_inspector.Header);
        Assert.Same(Node("Idle"), _window.SelectedNode);

        _assets.Select(Wood);
        Assert.NotNull(_inspector.Material);
        Assert.Empty(_entities.Selected);
        AssertNoGraphSelection();

        _window.SelectTransition(AnimatorInspectorFixture.FromIdle, 201);
        Assert.Equal("Idle → Walk", Shown<AnimatorTransitionInspectorViewModel>().Title);
        Assert.Null(_inspector.Material);
        Assert.Equal(201, _window.SelectedEdge?.FileId);

        _entities.Set([_entity.Id], _entity.Id);
        Assert.NotNull(_inspector.Header);
        Assert.Null(_assets.Path);
        AssertNoGraphSelection();
    }

    [Fact]
    public void FixedNodes_ShowTheirTransitions()
    {
        _window.SelectedNode = Node("Any State");
        Assert.Equal(["Any State → Walk", "Any State → Idle"], Shown<AnimatorTransitionListViewModel>().Items.Select(item => item.Title));
        _window.SelectedNode = Node("Entry");
        var list = Shown<AnimatorTransitionListViewModel>();
        Assert.Equal(["Entry → Walk", "Entry → Idle"], list.Items.Select(item => item.Title));
        list.SelectedItem = list.Items[1];
        Assert.Equal("Entry → Idle", Shown<AnimatorTransitionInspectorViewModel>().Title);

        _window.SelectedNode = Node("Exit");
        Assert.Null(_inspector.AssetView);
        _window.SelectTransition(TransitionOwner.Entry, 999);
        _window.SelectTransition(TransitionOwner.Entry, 0);
        Assert.Null(_window.SelectedEdge);
    }

    [Fact]
    public void Exit_ClearsEntityAndAssetSelection()
    {
        _entities.Set([_entity.Id], _entity.Id);
        _window.SelectedNode = Node("Exit");
        Assert.Empty(_entities.Selected);
        Assert.Null(_inspector.Header);
        Assert.Same(Node("Exit"), _window.SelectedNode);

        _assets.Select(Wood);
        Assert.NotNull(_inspector.Material);
        _window.SelectedNode = Node("Exit");
        Assert.Null(_assets.Path);
        Assert.Null(_inspector.Material);
        Assert.Same(Node("Exit"), _window.SelectedNode);
    }

    [Fact]
    public void UndoingTheAddedState_ClosesItsInspector()
    {
        _window.AddState();
        _window.SelectedNode = Node("New State");
        Shown<AnimatorStateInspectorViewModel>();
        _undo.Undo();
        AssertNoGraphSelection();

        _window.SelectedNode = Node("Walk");
        _window.BeginTransition();
        Assert.Null(_inspector.AssetView);
        _window.SelectedNode = Node("Idle");
        _window.SelectTransition(TransitionOwner.State(AnimatorInspectorFixture.Walk), _window.Document!.Data.States[1].Transitions[0].FileId);
        Assert.Equal("Walk → Idle", Shown<AnimatorTransitionInspectorViewModel>().Title);
        _undo.Undo();
        AssertNoGraphSelection();
    }

    [Fact]
    public void EditingTheSameTarget_KeepsTheInspector()
    {
        _window.SelectedNode = Node("Idle");
        var state = Shown<AnimatorStateInspectorViewModel>();
        state.Speed = 3;
        Assert.Same(state, _inspector.AssetView);
        Assert.Equal(3, state.Speed);
        _undo.Undo();
        Assert.Same(state, _inspector.AssetView);
        Assert.Equal(1, state.Speed);

        _window.SelectedNode = Node("Any State");
        var list = Shown<AnimatorTransitionListViewModel>();
        list.Items[0].MoveDownCommand.Execute(null);
        Assert.Same(list, _inspector.AssetView);
        Assert.Equal([302L, 301L], list.Items.Select(item => item.FileId));

        _window.SelectTransition(AnimatorInspectorFixture.FromIdle, 201);
        var transition = Shown<AnimatorTransitionInspectorViewModel>();
        transition.Duration = float.NaN;
        var message = transition.Message;
        Assert.NotEmpty(message);
        _undo.Execute(AnimatorControllerCommands.Set(
            _window.Document!, "Test", data => AnimatorControllerEdit.SetState(data, AnimatorInspectorFixture.Walk, other => other with { Name = "Run" })));
        Assert.Same(transition, _inspector.AssetView);
        Assert.Equal(message, transition.Message);
        Assert.Equal("Idle → Run", transition.Title);
    }

    [Fact]
    public void SwitchingTheController_ReplacesTheInspector()
    {
        _window.SelectedNode = Node("Idle");
        var first = Shown<AnimatorStateInspectorViewModel>();
        var firstDocument = _window.Document!;

        _assets.Select(Other);
        AssertNoGraphSelection();
        _window.SelectedNode = Node("Idle");
        var second = Shown<AnimatorStateInspectorViewModel>();
        Assert.NotSame(first, second);
        second.Speed = 4;

        Assert.Equal(1, firstDocument.Data.States[0].Speed);
        Assert.Equal(4, _window.Document!.Data.States[0].Speed);
    }

    [Fact]
    public void MissingDestination_CanBeReplaced()
    {
        var sample = AnimatorInspectorFixture.Sample();
        var idle = sample.States[0];
        WriteController("Assets/Broken.controller", sample with
        {
            States = [idle with { Transitions = [idle.Transitions[0] with { Destination = 999 }] }, sample.States[1]],
            AnyStateTransitions = [sample.AnyStateTransitions[0] with { Destination = 999 }],
            EntryTransitions = [sample.EntryTransitions[0] with { Destination = 999 }],
        });
        _assets.Select("Assets/Broken.controller");
        string[] withExit = ["Idle", "Walk", "Exit", "（無い）"];
        string[] withoutExit = ["Idle", "Walk", "（無い）"];
        foreach (var (owner, destinations) in new[] { ("Idle", withExit), ("Any State", withoutExit), ("Entry", withoutExit) })
        {
            var (text, count) = (AnimatorControllerSerializer.Write(_window.Document!), _undo.UndoCount);
            _window.SelectedNode = Node(owner);
            var list = _inspector.AssetView as AnimatorTransitionListViewModel ?? Shown<AnimatorStateInspectorViewModel>().Transitions;
            list.SelectedItem = Assert.Single(list.Items);
            var model = Shown<AnimatorTransitionInspectorViewModel>();
            Assert.Equal($"{owner} → （無い）", model.Title);
            Assert.Equal(destinations, model.Destinations);
            Assert.Equal(destinations.Length - 1, model.DestinationIndex);
            model.DestinationIndex = -1;
            Assert.Equal(text, AnimatorControllerSerializer.Write(_window.Document!));
            Assert.Equal(count, _undo.UndoCount);

            model.DestinationIndex = 1;
            Assert.Equal($"{owner} → Walk", model.Title);
            Assert.Equal(destinations[..^1], model.Destinations);
            Assert.Equal(count + 1, _undo.UndoCount);
        }
        var data = _window.Document!.Data;
        Assert.Equal(
            [AnimatorInspectorFixture.Walk, AnimatorInspectorFixture.Walk, AnimatorInspectorFixture.Walk],
            [data.States[0].Transitions[0].Destination!.Value, data.AnyStateTransitions[0].Destination!.Value, data.EntryTransitions[0].Destination]);
    }
}

using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.Inspector;
using Xunit;

namespace SDEngine.Editor.Tests.Animator;

/// <summary>再生中の Animator の値を、本物の文書、Undo、選択、再生の状態につないで、パネルの ViewModel に出す。</summary>
public sealed class AnimatorLiveStateTests : IDisposable
{
    private const string Hero = "Assets/Hero.controller";
    private const string Other = "Assets/Other.controller";
    private const string HeroGuid = "11111111111111111111111111111111";
    private const string OtherGuid = "22222222222222222222222222222222";

    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();
    private readonly AssetSelectionService _assets = new();
    private readonly SelectionService _entities = new();
    private readonly SceneDocument _scene = new();
    private readonly FakeRuntimeChannel _channel = new(connected: true);
    private readonly PlaybackViewModel _playback;
    private readonly AnimatorLiveState _live;
    private readonly OpenAssetDocuments _documents;
    private readonly EntityData _hero;

    public AnimatorLiveStateTests()
    {
        _files.Write(Hero, Sample(Hero));
        _files.Write(Other, Sample(Other));
        _playback = new PlaybackViewModel(_channel);
        _live = new AnimatorLiveState(_channel, _playback);
        _documents = new OpenAssetDocuments(new DirtyAssetTracker(), _channel, null, null);
        _hero = AddEntity(HeroGuid);
    }

    public void Dispose()
    {
        _live.Dispose();
        _files.Dispose();
    }

    // 保存は、中の名前をファイルの名前に合わせる。初めから合わせておかないと、値を変えなくてもバイト列が変わる。
    private static string Sample(string path)
    {
        return AnimatorControllerSerializer.Write(new AnimatorControllerDocument(path, AnimatorControllerSamples.Full().Data, 401));
    }

    private static string? PathOfGuid(string guid) => guid == HeroGuid ? Hero : guid == OtherGuid ? Other : null;

    private EntityData AddEntity(string? controllerGuid)
    {
        List<ComponentData> components = [];
        if (controllerGuid is not null)
        {
            var animator = new ComponentData("Animator");
            animator.Set("controller", new JsonObject { ["guid"] = controllerGuid, ["fileID"] = 9100000 });
            components.Add(animator);
        }
        return _scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, components);
    }

    private AnimatorWindowViewModel NewWindow()
    {
        return new AnimatorWindowViewModel(_documents, _undo, _assets, _files.Full, _entities, null, _ => { }, _scene, PathOfGuid, _live);
    }

    // Hero を選んで、見えるパネルで再生している形。
    private AnimatorWindowViewModel OpenPlaying()
    {
        var window = NewWindow();
        _entities.Set([_hero.Id], _hero.Id);
        window.IsVisible = true;
        _playback.OnPlayStateChanged(PlaybackViewModel.Playing);
        _channel.Clear();
        return window;
    }

    private AnimatorStateChanged State(
        long current, double currentProgress = 0, long next = 0, double nextProgress = 0, long transition = 0, double weight = 0,
        string controller = HeroGuid, params (string Name, JsonNode? Value)[] parameters)
    {
        return new AnimatorStateChanged
        {
            Entity = _hero.Id.ToString(),
            Controller = controller,
            CurrentState = current,
            CurrentProgress = (float)currentProgress,
            NextState = next,
            NextProgress = (float)nextProgress,
            Transition = transition,
            Weight = (float)weight,
            Parameters = parameters.Select(parameter => new AnimatorParameterEntry { Name = parameter.Name, Value = parameter.Value }).ToList(),
        };
    }

    private static (string Name, JsonNode? Value)[] AllValues(double speed = 1, int count = 5, bool grounded = false, bool jump = true)
    {
        return
        [
            ("Speed", JsonValue.Create(speed)), ("Count", JsonValue.Create(count)),
            ("Grounded", JsonValue.Create(grounded)), ("Jump", JsonValue.Create(jump)),
        ];
    }

    private static AnimatorNodeViewModel Node(AnimatorWindowViewModel window, long fileId) =>
        window.Nodes.Single(node => node.Kind == AnimatorNodeKind.State && node.FileId == fileId);

    private static AnimatorParameterRowViewModel Row(AnimatorWindowViewModel window, string name) =>
        window.Parameters.Single(row => row.Name == name);

    private IReadOnlyList<string> Subscriptions() => _channel.Sent<SubscribeAnimatorState>().Select(message => message.Entity).ToList();

    private static void AssertNoHighlight(AnimatorWindowViewModel window)
    {
        Assert.All(window.Nodes, node =>
        {
            Assert.False(node.IsActive);
            Assert.False(node.IsNext);
            Assert.Null(node.Progress);
        });
        Assert.Null(window.ActiveTransition);
    }

    [Fact]
    public void ReceivedState_HighlightsTheNodeAndTheEdge()
    {
        using var window = OpenPlaying();

        _live.Receive(State(101, 0.5, next: 102, nextProgress: 0.25, transition: 201, weight: 0.4));

        Assert.True(Node(window, 101).IsActive);
        Assert.False(Node(window, 101).IsNext);
        Assert.True(Node(window, 102).IsNext);
        Assert.False(Node(window, 102).IsActive);
        Assert.Equal(201, window.ActiveTransition!.FileId);
        Assert.Equal(0.4, window.ActiveTransition.Weight, 4);
        Assert.Null(Node(window, 103).Progress);
        Assert.All(window.Nodes.Where(node => node.Kind != AnimatorNodeKind.State), node => Assert.Null(node.Progress));

        _live.Receive(State(102, 0.5));

        Assert.True(Node(window, 102).IsActive);
        Assert.Single(window.Nodes, node => node.IsActive);
        Assert.DoesNotContain(window.Nodes, node => node.IsNext);
        Assert.Null(window.ActiveTransition);
        Assert.Null(Node(window, 101).Progress);
    }

    [Fact]
    public void Progress_FollowsTheLoopSetting()
    {
        using var window = OpenPlaying();

        // 101 は Loop がオン、102 はオフ。
        _live.Receive(State(101, 2.25));
        Assert.Equal(0.25, Node(window, 101).Progress!.Value, 4);
        _live.Receive(State(101, -0.25));
        Assert.Equal(0.75, Node(window, 101).Progress!.Value, 4);
        _live.Receive(State(102, 2.25));
        Assert.Equal(1, Node(window, 102).Progress!.Value, 4);
        _live.Receive(State(102, -0.25));
        Assert.Equal(0, Node(window, 102).Progress!.Value, 4);
    }

    [Fact]
    public void TransitionToTheSameState_ShowsTheCurrentProgress()
    {
        using var window = OpenPlaying();

        _live.Receive(State(101, 0.75, next: 101, nextProgress: 0.1, transition: 201, weight: 0.5));

        Assert.True(Node(window, 101).IsActive);
        Assert.True(Node(window, 101).IsNext);
        Assert.Equal(0.75, Node(window, 101).Progress!.Value, 4);
    }

    [Fact]
    public void StateOfAnotherController_IsNotShown()
    {
        using var window = OpenPlaying();

        // 番号は同じで、Controller が違う。
        _live.Receive(State(101, 0.5, next: 102, transition: 201, weight: 0.5, controller: OtherGuid, parameters: AllValues()));
        AssertNoHighlight(window);
        Assert.Equal(0.5, Row(window, "Speed").NumberValue, 4);
        Assert.True(Row(window, "Speed").IsValueEnabled);

        _live.Receive(State(101) with { Entity = EntityId.NewId().ToString() });
        AssertNoHighlight(window);

        _live.Receive(State(101));
        Assert.True(Node(window, 101).IsActive);
    }

    [Fact]
    public void StopAndDisconnect_ClearTheHighlight()
    {
        using var window = OpenPlaying();
        _live.Receive(State(101, 0.5, next: 102, transition: 201, weight: 0.5, parameters: AllValues()));
        Assert.Equal(1, Row(window, "Speed").NumberValue, 4);

        _playback.OnPlayStateChanged(PlaybackViewModel.Stopped);

        AssertNoHighlight(window);
        Assert.Equal(0.5, Row(window, "Speed").NumberValue, 4);
        Assert.Equal(2, Row(window, "Count").NumberValue);
        Assert.True(Row(window, "Grounded").BoolValue);
        Assert.False(Row(window, "Jump").BoolValue);

        _playback.OnPlayStateChanged(PlaybackViewModel.Playing);
        _live.Receive(State(101, 0.5, parameters: AllValues()));
        Assert.True(Node(window, 101).IsActive);

        _channel.RaiseDisconnected();

        AssertNoHighlight(window);
        Assert.Equal(0.5, Row(window, "Speed").NumberValue, 4);
    }

    [Fact]
    public void ValueChangedWhilePlaying_IsNotWritten()
    {
        using var window = OpenPlaying();
        var before = File.ReadAllBytes(_files.Full(Hero));
        _live.Receive(State(101, parameters: AllValues()));

        Row(window, "Speed").NumberValue = 3;
        Row(window, "Count").NumberValue = 8;
        Row(window, "Grounded").BoolValue = true;
        // 立っている Trigger を押すと、下げる。
        Row(window, "Jump").BoolValue = false;

        var sent = _channel.Sent<SetAnimatorParameter>();
        Assert.Equal(["Speed", "Count", "Grounded", "Jump"], sent.Select(message => message.Name));
        Assert.Equal(["3", "8", "true", "false"], sent.Select(message => message.Value!.ToJsonString()));
        Assert.All(sent, message => Assert.Equal(_hero.Id.ToString(), message.Entity));
        Assert.Equal(0, _undo.UndoCount);
        Assert.False(window.Document!.IsDirty);
        // 受けるまで、表示は前の値。
        Assert.Equal(1, Row(window, "Speed").NumberValue, 4);

        _playback.OnPlayStateChanged(PlaybackViewModel.Stopped);
        window.Document.Save();

        Assert.Equal(before, File.ReadAllBytes(_files.Full(Hero)));
        Assert.Equal(0.5, Row(window, "Speed").NumberValue, 4);
        Assert.Equal(2, Row(window, "Count").NumberValue);
        Assert.True(Row(window, "Grounded").BoolValue);
        Assert.False(Row(window, "Jump").BoolValue);
    }

    [Fact]
    public void NumbersWhilePlaying_AreConvertedOrRefused()
    {
        using var window = OpenPlaying();
        _live.Receive(State(101, parameters: AllValues()));
        var count = Row(window, "Count");
        var speed = Row(window, "Speed");
        List<string> raised = [];
        count.PropertyChanged += (_, e) => raised.Add("Count." + e.PropertyName);
        speed.PropertyChanged += (_, e) => raised.Add("Speed." + e.PropertyName);

        void Refused(AnimatorParameterRowViewModel row, double value)
        {
            raised.Clear();
            row.NumberValue = value;
            Assert.NotEmpty(window.Message);
            Assert.Contains(raised, name => name.EndsWith(nameof(AnimatorParameterRowViewModel.NumberValue), StringComparison.Ordinal));
        }

        count.NumberValue = 2.7;
        Assert.Empty(window.Message);
        count.NumberValue = -1.5;
        Refused(count, 3e9);
        Refused(count, double.NaN);
        speed.NumberValue = 2;
        Assert.Empty(window.Message);
        Refused(speed, double.NaN);
        Refused(speed, 1e300);

        var sent = _channel.Sent<SetAnimatorParameter>();
        Assert.Equal(["Count:2", "Count:-1", "Speed:2"], sent.Select(message => $"{message.Name}:{message.Value!.ToJsonString()}"));
        Assert.Equal(5, count.NumberValue);
        Assert.Equal(1, speed.NumberValue, 4);
        Assert.Equal(0, _undo.UndoCount);
    }

    [Fact]
    public void ReceivedValues_DoNotReplaceTheEditedField()
    {
        using var window = OpenPlaying();
        _live.Receive(State(101, parameters: AllValues(speed: 1)));
        var speed = Row(window, "Speed");
        Assert.Equal(1, speed.NumberValue, 4);

        speed.IsEditing = true;
        var raised = 0;
        PropertyChangedEventHandler count = (_, e) => raised += e.PropertyName == nameof(AnimatorParameterRowViewModel.NumberValue) ? 1 : 0;
        speed.PropertyChanged += count;
        _live.Receive(State(101, parameters: AllValues(speed: 2)));
        Assert.Equal(1, speed.NumberValue, 4);
        Assert.Equal(0, raised);

        speed.IsEditing = false;
        Assert.Equal(2, speed.NumberValue, 4);

        speed.IsEditing = true;
        raised = 0;
        _playback.OnPlayStateChanged(PlaybackViewModel.Stopped);
        Assert.True(speed.IsEditing);
        Assert.Equal(0.5, speed.NumberValue, 4);
        Assert.True(raised > 0);
    }

    [Fact]
    public void ParametersWhilePlaying_FollowTheMeasuredRules()
    {
        using var window = OpenPlaying();
        _live.Receive(State(101, parameters: AllValues()));
        var rows = window.Parameters.Count;

        Assert.False(window.CanAddParameter);
        window.AddParameter(AnimatorParameterType.Float);
        Assert.Equal(rows, window.Parameters.Count);
        Assert.Equal(0, _undo.UndoCount);

        Row(window, "Count").CommitName("Number");
        Assert.Equal(1, _undo.UndoCount);
        var number = Row(window, "Number");
        Assert.False(number.IsValueEnabled);
        Assert.Equal(2, number.NumberValue);
        number.NumberValue = 9;
        Assert.Empty(_channel.Sent<SetAnimatorParameter>());
        Assert.Equal(2, window.Document!.Data.Parameters.Single(parameter => parameter.Name == "Number").DefaultInt);
        Assert.Equal(1, _undo.UndoCount);

        // Grounded は、どの遷移の条件にも使っていない。
        window.SelectedParameter = Row(window, "Grounded");
        window.DeleteSelected();
        Assert.Equal(2, _undo.UndoCount);
        Assert.Equal(rows - 1, window.Parameters.Count);

        _playback.OnPlayStateChanged(PlaybackViewModel.Paused);
        Assert.False(window.CanAddParameter);
        _playback.OnPlayStateChanged(PlaybackViewModel.Stopped);
        Assert.True(window.CanAddParameter);
    }

    [Fact]
    public void AlreadySelectedEntity_IsShownByTheConstructor()
    {
        // 作業フォルダは、プロジェクトの根ではない。相対パスのまま開くと、ここで失敗する。
        Assert.NotEqual(Path.GetFullPath(_files.Root), Path.GetFullPath(Directory.GetCurrentDirectory()));
        _entities.Set([_hero.Id], _hero.Id);

        using (var window = NewWindow())
        {
            Assert.Equal(_files.Full(Hero), window.Document!.Path, ignoreCase: true);
            Assert.Equal(_hero.Id, _live.Target);
        }

        _live.Target = null;
        _entities.Clear();
        _assets.Select(Other);
        using (var window = NewWindow())
        {
            Assert.Equal(_files.Full(Other), window.Document!.Path, ignoreCase: true);
            Assert.Null(_live.Target);
        }
    }

    [Fact]
    public void ValueChangedWhileStopped_EditsTheDocument()
    {
        using var window = NewWindow();
        _entities.Set([_hero.Id], _hero.Id);
        window.IsVisible = true;
        _channel.Clear();

        Row(window, "Speed").NumberValue = 3;

        Assert.Equal(1, _undo.UndoCount);
        Assert.Equal(3, window.Document!.Data.Parameters[0].DefaultFloat);
        Assert.Empty(_channel.SentEnvelopes);
    }

    [Fact]
    public void Subscription_FollowsThePanelAndTheTarget()
    {
        using var window = NewWindow();
        var other = AddEntity(OtherGuid);
        var a = _hero.Id.ToString();
        var b = other.Id.ToString();
        List<string> expected = [];

        void Step(Action action, params string[] sent)
        {
            action();
            expected.AddRange(sent);
            Assert.Equal(expected, Subscriptions());
        }

        Step(() => _entities.Set([_hero.Id], _hero.Id));
        Step(() => window.IsVisible = true);
        Step(() => _playback.OnPlayStateChanged(PlaybackViewModel.Playing), a);
        Step(() => _playback.OnPlayStateChanged(PlaybackViewModel.Paused));
        Step(() => _playback.OnPlayStateChanged(PlaybackViewModel.Playing));
        Step(() => _entities.Set([other.Id], other.Id), b);
        // 図の箱を選ぶと、Inspector がエンティティの選択を外す。対象は、最後に選んだエンティティのまま。
        Step(() =>
        {
            _entities.Clear();
            window.SelectedNode = Node(window, 101);
        });
        Step(_channel.RaiseDisconnected);
        Step(_channel.RaiseConnected, string.Empty);
        Step(() => _playback.OnPlayStateChanged(PlaybackViewModel.Playing), b);
        Step(() => window.IsVisible = false, string.Empty);
        Step(() => window.IsVisible = true, b);
        Step(() => _playback.OnPlayStateChanged(PlaybackViewModel.Stopped), string.Empty);
    }

    [Fact]
    public void SelectingAnEntity_ShowsItsController()
    {
        using var window = NewWindow();
        _assets.Select(Other);
        Assert.Equal(_files.Full(Other), window.Document!.Path, ignoreCase: true);
        window.IsVisible = true;
        _playback.OnPlayStateChanged(PlaybackViewModel.Playing);

        _entities.Set([_hero.Id], _hero.Id);
        Assert.Equal(_files.Full(Hero), window.Document!.Path, ignoreCase: true);
        Assert.Equal(_hero.Id, _live.Target);
        var sent = Subscriptions().Count;

        var cube = AddEntity(null);
        _entities.Set([cube.Id], cube.Id);
        Assert.Equal(_files.Full(Hero), window.Document!.Path, ignoreCase: true);
        Assert.Equal(_hero.Id, _live.Target);

        _entities.Clear();
        Assert.Equal(_files.Full(Hero), window.Document!.Path, ignoreCase: true);
        Assert.Equal(_hero.Id, _live.Target);
        Assert.Equal(sent, Subscriptions().Count);
    }

    [Fact]
    public void SelectingAPlayOnlyEntity_ShowsItsController()
    {
        var schema = InspectorFixture.Create().Schema;
        var hierarchy = new PlayHierarchyStore(_scene, _entities, schema);
        using var playEntity = new PlayEntityStore(hierarchy, _scene, _entities, schema, _channel, TimeProvider.System, null);
        using var window = new AnimatorWindowViewModel(
            _documents, _undo, _assets, _files.Full, _entities, null, _ => { }, _scene, PathOfGuid, _live, playEntity);
        _entities.Set([_hero.Id], _hero.Id);
        window.IsVisible = true;
        _playback.OnPlayStateChanged(PlaybackViewModel.Playing);
        var spawned = EntityId.NewId();
        hierarchy.Apply(new PlayHierarchy
        {
            Reset = true,
            Scenes = [new PlaySceneItem { Handle = 0, Name = "A", IsActive = true, IsLoaded = true }],
            Entities =
            [
                new PlayEntityItem { Id = _hero.Id.ToString(), Index = 0, Name = "Hero", Components = ["Animator"] },
                new PlayEntityItem { Id = spawned.ToString(), Index = 1, Name = "Spawned", Components = ["Animator"] },
            ],
        });
        PlayEntityValues Values(string guid) => new()
        {
            Entity = spawned.ToString(),
            Components = new JsonObject
            {
                ["Animator"] = new JsonObject { ["controller"] = new JsonObject { ["guid"] = guid, ["fileID"] = 9100000 } },
            },
        };
        _channel.Clear();

        _entities.Set([spawned], spawned);

        Assert.Equal(spawned, _live.Target);
        Assert.Equal([spawned.ToString()], Subscriptions());
        // 木には型の名前しか無いので、値が届くまでは前のまま。
        Assert.Equal(_files.Full(Hero), window.Document!.Path, ignoreCase: true);

        playEntity.Apply(Values(OtherGuid));
        Assert.Equal(_files.Full(Other), window.Document!.Path, ignoreCase: true);
        _live.Receive(State(101, controller: OtherGuid) with { Entity = spawned.ToString() });
        Assert.True(Node(window, 101).IsActive);

        playEntity.Apply(Values(HeroGuid));
        Assert.Equal(_files.Full(Hero), window.Document!.Path, ignoreCase: true);
        Assert.Equal([spawned.ToString()], Subscriptions());
    }

    [Fact]
    public void Attach_ReceivesThroughTheRouter()
    {
        using var window = OpenPlaying();
        using var router = new RuntimeEventRouter(_channel);
        _live.Attach(router);

        _channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, AnimatorStateChanged.MessageType, State(101)));

        Assert.True(Node(window, 101).IsActive);
        Assert.Equal("Active", Node(window, 101).ItemStatus);
    }
}

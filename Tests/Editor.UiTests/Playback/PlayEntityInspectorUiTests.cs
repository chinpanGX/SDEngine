using System.Text.Json.Nodes;
using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Playback;

// 再生中だけあるエンティティを Inspector で編集すると、ランタイムの値が変わる（L2）。本物の Runtime.exe をつなぐ。
// Instantiate は、SceneSwitchScript.dll の SceneSwitchSystem に、エンティティの名前で頼む。
// ボタンは UIA の Invoke で押し、行はキーのメッセージで選ぶ（実際のマウスとキーボードは使わない）。
public sealed class PlayEntityInspectorUiTests
{
    private const string Play = "Playback.Play";
    private const string Trigger = "FixtureInstantiate:" + PlayProject.SpawnedGuid;
    // SceneSwitchSystem は、Instantiate を済ませると、頼んだエンティティの名前をこれに変える。
    private const string Instantiated = "FixtureInstantiated";
    private const string PositionX = "Inspector.Transform.localPosition.X";
    private const string PositionY = "Inspector.Transform.localPosition.Y";
    private const int UpKey = 0x26;
    private const int DownKey = 0x28;
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    [DesktopFact]
    public void Play_EditingASpawnedTransform_ChangesTheRuntime()
    {
        EditingASpawnedTransformChangesTheRuntime("--null-render");
    }

    [GpuDesktopFact]
    public void Play_EditingASpawnedTransform_OnTheGpuRuntime()
    {
        EditingASpawnedTransformChangesTheRuntime("--debug-layer");
    }

    [Fact]
    public async Task Play_EditingASpawnedTransform_ReachesTheWorld()
    {
        using var rig = new Rig();
        await rig.ConnectAsync();
        var appliedBefore = rig.AppliedCount;

        rig.Playback.PlayCommand.Execute(null);
        await WaitUntilAsync(() => rig.Playback.State == PlaybackViewModel.Playing, "再生の確認（PlayStateChanged）");
        var spawned = await rig.SelectSpawnedAsync();

        rig.Inspector.Transform!.Position.X.Commit(12f);

        await WaitUntilAsync(() => HasX(rig.Dump(spawned), 12), "ランタイムの Spawned の x が 12 になる");
        Assert.Equal(SyncState.Synced, rig.Session.State);
        Assert.Equal(appliedBefore, rig.AppliedCount);
        // 編集中のシーンには、Spawned が無いまま。
        Assert.Null(rig.Scene.Find(spawned));
    }

    private static void EditingASpawnedTransformChangesTheRuntime(string runtimeArgument)
    {
        using var project = new PlayProject(Trigger);
        using var app = project.Launch(runtimeArgument);
        app.ObserveText("Status.Connection", until: "Runtime: Connected", TimeSpan.FromSeconds(30));
        WaitUntil(app, () => HasRow(app, Trigger), "編集中のシーンの行が出る");

        Press(app, Play);
        WaitUntil(app, () => HasRow(app, PlayProject.SpawnedName), "Instantiate したものの行が出る");
        SelectRow(app, PlayProject.SpawnedName);
        WaitUntil(app, () => Find(app, PositionX) is not null, "Spawned の Transform の欄が出る");

        var box = app.Inspector().TextBox(PositionX);
        box.Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
        box.Text = "12";
        app.Inspector().TextBox(PositionY).Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
        WaitUntil(app, () => TextOf(app, PositionX) == "12", "確定した値が欄に残る");

        // 選び直すと、欄はランタイムから届いた値で作り直される。
        SelectRow(app, Instantiated);
        SelectRow(app, PlayProject.SpawnedName);
        WaitUntil(app, () => TextOf(app, PositionX) == "12", "選び直しても、欄が 12 のまま");

        Press(app, Play);
        WaitUntil(
            app,
            () => !HasRow(app, PlayProject.SpawnedName) && HasRow(app, Trigger) && Find(app, PositionX) is null,
            "止めると、Spawned の行も欄も消える");
        if (runtimeArgument == "--debug-layer")
        {
            // エラーか警告があると、後ろに件数が付く。
            Assert.Equal("Debug Layer ON", Find(app, "Status.DebugLayer")?.Name);
        }
        app.CloseNormally();
    }

    // 行を、利用者がキーで選ぶのと同じ道で選ぶ。WPF の窓に送ったマウスのメッセージは、クリックにならない。
    private static void SelectRow(EditorApp app, string name)
    {
        var list = Find(app, "HierarchyList") ?? throw new InvalidOperationException("HierarchyList が無い");
        list.Focus(); // 本物の入力: 一覧をキーの届け先にするための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
        var hwnd = app.MainWindow.Properties.NativeWindowHandle.Value;
        var rows = list.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem)).Select(row => row.Name).ToList();
        for (var step = 0; step < rows.Count && SelectedRow(app) != name; step++)
        {
            // 何も選んでいないときの Down は、先頭の行を選ぶ。
            var before = SelectedRow(app);
            var down = before is null || rows.IndexOf(before) < rows.IndexOf(name);
            NativeWindows.PostKeyDown(hwnd, down ? DownKey : UpKey);
            WaitUntil(app, () => SelectedRow(app) != before, $"矢印キーで隣の行が選ばれる（今は {before}）");
        }
        Assert.Equal(name, SelectedRow(app));
    }

    private static string? SelectedRow(EditorApp app)
    {
        return Find(app, "HierarchyList")
            ?.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem))
            .FirstOrDefault(row => row.Patterns.SelectionItem.PatternOrDefault?.IsSelected.ValueOrDefault == true)?.Name;
    }

    private static AutomationElement? Find(EditorApp app, string id)
    {
        return app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId(id));
    }

    private static string? TextOf(EditorApp app, string id)
    {
        return Find(app, id)?.AsTextBox().Text;
    }

    private static bool HasRow(EditorApp app, string name)
    {
        return Find(app, "HierarchyList")
            ?.FindFirstChild(cf => cf.ByControlType(ControlType.ListItem).And(cf.ByName(name))) is not null;
    }

    private static void Press(EditorApp app, string id) =>
        (Find(app, id) ?? throw new InvalidOperationException($"ボタン（{id}）が無い")).Patterns.Invoke.Pattern.Invoke();

    private static void WaitUntil(EditorApp app, Func<bool> condition, string what)
    {
        if (!SpinWait.SpinUntil(condition, s_wait))
        {
            var rows = Find(app, "HierarchyList")
                ?.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem)).Select(row => row.Name) ?? [];
            Assert.Fail(
                $"{s_wait.TotalSeconds} 秒以内に起きなかった: {what}。行: [{string.Join(", ", rows)}]、選択: {SelectedRow(app)}、X: {TextOf(app, PositionX)}");
        }
    }

    private static async Task WaitUntilAsync(Func<bool> condition, string what)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (!condition())
        {
            if (DateTime.UtcNow > deadline)
            {
                throw new TimeoutException($"{s_wait.TotalSeconds} 秒以内に起きなかった: {what}");
            }
            await Task.Delay(50);
        }
    }

    private static bool HasX(DumpWorldResult result, double x)
    {
        return result.Found
            && result.Components?["Transform"]?["localPosition"] is JsonArray position
            && Math.Abs(position[0]!.GetValue<double>() - x) < 1e-4;
    }

    // Editor.Core を、窓と同じ順に組んで、描かない Runtime.exe につなぐ。
    private sealed class Rig : IDisposable
    {
        private readonly Lock _gate = new();
        private readonly PlayProject _project = new(Trigger);
        private readonly RuntimeConnectionManager _manager;
        private readonly RuntimeEventRouter _router;
        private readonly EditCommandBuilder _edits;
        private readonly RuntimeQueryClient _client;
        private readonly PlayHierarchyStore _hierarchy;
        private readonly PlayEntityStore _entities;
        private readonly SelectionService _selection = new();
        private readonly SelectionSync _selectionSync;
        private int _applied;
        private EntityId? _spawned;

        public Rig()
        {
            var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
                BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
            var scenePath = Path.Combine(_project.Root, PlayProject.SceneA);
            Scene.ReplaceAll(SceneYaml.Read(File.ReadAllText(scenePath), schema));
            Scene.SetFilePath(scenePath);

            _manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--null-render", "--project-dir", _project.Root]);
            Session = new SyncSession(
                _manager.Channel, Scene, schema, null, TimeProvider.System,
                new SyncSessionOptions { DigestInterval = TimeSpan.FromMilliseconds(300) });
            _manager.AttachSync(Session);
            Session.SyncApplied += _ => Interlocked.Increment(ref _applied);
            _edits = new EditCommandBuilder(Scene, Session);
            _client = new RuntimeQueryClient(_manager.Channel);
            _router = new RuntimeEventRouter(Session);
            Playback = new PlaybackViewModel(Session);
            Playback.Attach(_router);
            Playback.AttachSync(Session);
            Playback.SendPlaySceneFrom(() => PlayScenePath.Resolve(_project.Root, Scene.FilePath, false));
            var playValues = new PlayValueStore();
            playValues.Attach(_router, Playback);
            _hierarchy = new PlayHierarchyStore(Scene, _selection, schema);
            _hierarchy.Attach(_router, Playback);
            // 木を書き換えるのは、受信のスレッド。名前は、書き換えが済んだ所で、同じスレッドで探す。
            _hierarchy.Applied += FindSpawned;
            _entities = new PlayEntityStore(_hierarchy, Scene, _selection, schema, _manager.Channel, TimeProvider.System, null);
            _entities.Attach(_router);
            playValues.Connect(_entities);
            // ランタイムは、選んだエンティティの値だけを送る。
            _selectionSync = new SelectionSync(_selection, _manager.Channel);
            Inspector = new InspectorViewModel(Scene, _selection, new UndoStack(), schema, playValues: playValues, playEntity: _entities);
        }

        public SceneDocument Scene { get; } = new();

        public SyncSession Session { get; }

        public PlaybackViewModel Playback { get; }

        public InspectorViewModel Inspector { get; }

        public int AppliedCount => Volatile.Read(ref _applied);

        private EntityId? Spawned
        {
            get
            {
                lock (_gate)
                {
                    return _spawned;
                }
            }
            set
            {
                lock (_gate)
                {
                    _spawned = value;
                }
            }
        }

        public async Task ConnectAsync()
        {
            _manager.Start();
            await _manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
            await WaitUntilAsync(() => Count() == 1, "最初の同期");
        }

        // Instantiate したものを選び、ランタイムから値が届いて Transform の欄が出るまで待つ。
        public async Task<EntityId> SelectSpawnedAsync()
        {
            await WaitUntilAsync(() => Spawned is not null, "Instantiate したものが、再生中の木に出る");
            var id = Spawned!.Value;
            _selection.Set([id], id);
            await WaitUntilAsync(() => _entities.FindComponent(id, "Transform") is not null && Inspector.Transform is not null, "Spawned の Transform の欄が出る");
            return id;
        }

        public DumpWorldResult Dump(EntityId id)
        {
            return _client.AskAsync<DumpWorld, DumpWorldResult>(DumpWorld.MessageType, new DumpWorld { Guid = id.ToString() }).GetAwaiter().GetResult();
        }

        public void Dispose()
        {
            Inspector.Dispose();
            _selectionSync.Dispose();
            _entities.Dispose();
            _edits.Dispose();
            _client.Dispose();
            _router.Dispose();
            Session.Dispose();
            _manager.Dispose();
            _project.Dispose();
        }

        // GUID を渡さない問い合わせは、ワールドのエンティティの数を返す。
        private int Count()
        {
            return _client.AskAsync<DumpWorld, DumpWorldResult>(DumpWorld.MessageType, new DumpWorld()).GetAwaiter().GetResult().EntityCount;
        }

        private void FindSpawned()
        {
            Spawned ??= _hierarchy.Document.Entities()
                .FirstOrDefault(entity => entity.FindComponent("EntityInfo")?.Get("name")?.GetValue<string>() == PlayProject.SpawnedName)?.Id;
        }
    }
}

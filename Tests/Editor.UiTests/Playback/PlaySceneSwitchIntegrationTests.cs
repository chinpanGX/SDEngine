using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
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

// 再生中に、スクリプトがシーンを切り替える（L2-i）。Editor.Core を、実際の Runtime.exe につなぐ。
// 切り替えるのは、SceneSwitchScript.dll の SceneSwitchSystem。名前が FixtureLoadScene:<シーン> のエンティティを見て切り替える。
public sealed class PlaySceneSwitchIntegrationTests
{
    private const string CubeGuid = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a101";
    private const string TriggerGuid = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a102";
    private const string SceneAGuid = "c1c1c1c1c1c1c1c1c1c1c1c1c1c1c10a";
    private const string SceneBGuid = "c1c1c1c1c1c1c1c1c1c1c1c1c1c1c10b";
    private const string BrokenProfileGuid = "0a1b2c3d4e5f4a6b8c7d9e0f1a2b3c4d";
    private const string UnknownGuid = "ffffffffffffffffffffffffffffffff";
    private const string ControllerGuid = "0a1b2c3d4e5f4a6b8c7d9e0f1a2b3c4e";
    private const string ControllerPath = "Assets/Settings/play.controller";
    private const string BrokenProfileWarning = "エディタの再生: Volume Profile を読めない: Assets/Settings/broken.volumeprofile";
    private const string UnknownClipWarning = "GUID の表に無い .vrma（再生しない）: " + UnknownGuid;
    private static readonly string[] s_sceneBGuids =
    [
        "b1b1b1b1b1b1b1b1b1b1b1b1b1b1b101", "b1b1b1b1b1b1b1b1b1b1b1b1b1b1b102", "b1b1b1b1b1b1b1b1b1b1b1b1b1b1b103",
    ];
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);
    private static readonly UTF8Encoding s_utf8 = new(false);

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

    private static void AddEntity(SceneDocument scene, SchemaDocument schema, string guid, string name, double x, params ComponentData[] extra)
    {
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        info.Set("name", JsonValue.Create(name));
        var transform = ComponentData.CreateDefault(schema, "Transform");
        transform.Set("localPosition", new JsonArray(x, 0.0, 0.0));
        scene.CreateEntity(EntityId.Parse(guid), null, scene.Roots.Count, [info, transform, .. extra]);
    }

    // A は 2 個（Cube と、切り替えを頼むエンティティ）。
    private static SceneDocument SceneA(SchemaDocument schema, string target, double cubeX)
    {
        var scene = new SceneDocument();
        AddEntity(scene, schema, CubeGuid, "Cube", cubeX);
        AddEntity(scene, schema, TriggerGuid, "FixtureLoadScene:" + target, 0);
        return scene;
    }

    // 一時プロジェクトと、つないだエディタの側の部品。
    private sealed class Rig : IDisposable
    {
        private readonly Lock _gate = new();
        private readonly List<SyncReason> _applied = [];
        private readonly List<DigestResult> _results = [];
        private readonly List<string> _logLines = [];
        private readonly TempFolder _project = TempFolder.Create();
        private readonly RuntimeConnectionManager _manager;
        private readonly RuntimeEventRouter _router;
        private readonly EditCommandBuilder _edits;
        private readonly InspectorViewModel _inspector;
        private readonly SelectionService _selection = new();

        // target は、A の切り替えを頼むエンティティが指すシーン。windowed なら、描くランタイムで、B が壊れた Profile と、GUID の表に無い動きを使う。
        public Rig(string target, bool windowed)
        {
            Schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
                BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
            var scenes = Path.Combine(_project.Path, "Assets", "Scenes");
            var settings = Path.Combine(_project.Path, "Assets", "Settings");
            var scripts = Path.Combine(_project.Path, "Library", "ScriptAssemblies");
            foreach (var folder in new[] { scenes, settings, scripts })
            {
                Directory.CreateDirectory(folder);
            }

            // ファイルの A の Cube は x = 1。エディタのデータは x = 5（保存していない変更）。
            WriteAsset(Path.Combine(scenes, "A.scene"), SceneYaml.Write(SceneA(Schema, target, 1), Schema), SceneAGuid);
            var sceneB = new SceneDocument();
            for (var index = 0; index < s_sceneBGuids.Length; index++)
            {
                ComponentData[] extra = [];
                if (windowed && index == 0)
                {
                    var volume = ComponentData.CreateDefault(Schema, "Volume");
                    volume.Set("profile", JsonValue.Create(BrokenProfileGuid));
                    var animator = ComponentData.CreateDefault(Schema, "Animator");
                    animator.Set("clips", new JsonArray(new JsonObject { ["guid"] = UnknownGuid, ["fileID"] = 0 }));
                    extra = [volume, animator];
                }
                else if (windowed && index == 1)
                {
                    var animator = ComponentData.CreateDefault(Schema, "Animator");
                    animator.Set("controller", new JsonObject { ["guid"] = ControllerGuid, ["fileID"] = 9100000 });
                    extra = [animator];
                }
                AddEntity(sceneB, Schema, s_sceneBGuids[index], "B" + index, index, extra);
            }
            WriteAsset(Path.Combine(scenes, "B.scene"), SceneYaml.Write(sceneB, Schema), SceneBGuid);
            if (windowed)
            {
                WriteAsset(Path.Combine(settings, "broken.volumeprofile"), "[broken", BrokenProfileGuid);
                // 状態が 0 個なので、読んだときに警告が 1 行出る。ランタイムが読み終えたことが、これで分かる。
                WriteAsset(
                    Path.Combine(settings, "play.controller"),
                    AnimatorControllerSerializer.Write(new AnimatorControllerDocument()),
                    ControllerGuid);
            }
            File.WriteAllText(
                Path.Combine(settings, "EditorBuildSettings.asset"),
                "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!1045 &1\nEditorBuildSettings:\n  m_ObjectHideFlags: 0\n  serializedVersion: 2\n  m_Scenes:\n"
                + $"  - enabled: 1\n    path: Assets/Scenes/A.scene\n    guid: {SceneAGuid}\n"
                + $"  - enabled: 1\n    path: Assets/Scenes/B.scene\n    guid: {SceneBGuid}\n",
                s_utf8);
            // テストの dll と同じ構成のものを写す。
            var configuration = Path.GetFileName(Path.GetDirectoryName(BuildOutput.BinFile("SceneSwitchScript.dll"))!);
            File.Copy(
                Path.Combine(BuildOutput.BuildRoot, "tests", configuration, "SceneSwitchScript.dll"),
                Path.Combine(scripts, "SceneSwitchScript.dll"));

            Scene = SceneA(Schema, target, 5);
            Scene.SetFilePath(Path.Combine(scenes, "A.scene"));

            string[] arguments = windowed
                ? ["--project-dir", _project.Path, "--debug-layer", .. RuntimeExe.DataArguments]
                : ["--null-render", "--project-dir", _project.Path];
            _manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, arguments);
            Session = new SyncSession(
                _manager.Channel, Scene, Schema, null, TimeProvider.System,
                new SyncSessionOptions { DigestInterval = TimeSpan.FromMilliseconds(300) });
            _manager.AttachSync(Session);
            Session.SyncApplied += reason =>
            {
                lock (_gate)
                {
                    _applied.Add(reason);
                }
            };
            Session.MessageReceived += envelope =>
            {
                lock (_gate)
                {
                    if (envelope.Type == DigestResult.MessageType)
                    {
                        _results.Add(envelope.ReadBody<DigestResult>());
                    }
                    else if (envelope.Type == LogBatch.MessageType)
                    {
                        _logLines.AddRange(envelope.ReadBody<LogBatch>().Entries.Select(entry => entry.Message));
                    }
                }
            };
            _edits = new EditCommandBuilder(Scene, Session);
            Client = new RuntimeQueryClient(_manager.Channel);
            _router = new RuntimeEventRouter(Session);
            Playback = new PlaybackViewModel(Session);
            Playback.Attach(_router);
            Playback.AttachSync(Session);
            Playback.SendPlaySceneFrom(() => PlayScenePath.Resolve(_project.Path, Scene.FilePath, false));
            _inspector = new InspectorViewModel(Scene, _selection, new UndoStack(), Schema);
        }

        public SchemaDocument Schema { get; }

        public SceneDocument Scene { get; }

        public SyncSession Session { get; }

        public RuntimeQueryClient Client { get; }

        public PlaybackViewModel Playback { get; }

        public int AppliedCount
        {
            get
            {
                lock (_gate)
                {
                    return _applied.Count;
                }
            }
        }

        public int BrokenProfileWarnings => CountLogLines(BrokenProfileWarning);

        public int CountLogLines(string text)
        {
            lock (_gate)
            {
                return _logLines.Count(line => line.Contains(text, StringComparison.Ordinal));
            }
        }

        // 失敗の原因を、ランタイムのログから読めるようにする。
        private string LastLogLines()
        {
            lock (_gate)
            {
                return string.Join('\n', _logLines.TakeLast(15));
            }
        }

        public void WriteController(string text)
        {
            File.WriteAllText(Path.Combine(_project.Path, ControllerPath), text, s_utf8);
        }

        private static void WriteAsset(string path, string text, string guid)
        {
            File.WriteAllText(path, text, s_utf8);
            File.WriteAllText(path + ".meta", $"fileFormatVersion: 2\nguid: {guid}\nDefaultImporter:\n  userData: \"\"\n", s_utf8);
        }

        public async Task ConnectAsync()
        {
            _manager.Start();
            await _manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
            await WaitForCubeAsync(result => result.Found, "最初の同期");
        }

        // Inspector の欄から、Cube の x を変える。
        public void CommitCubeX(float x)
        {
            var cube = EntityId.Parse(CubeGuid);
            _selection.Set([cube], cube);
            _inspector.Transform!.Position.X.Commit(x);
        }

        public double EditorCubeX()
        {
            return Scene.Find(EntityId.Parse(CubeGuid))!.FindComponent("Transform")!.Get("localPosition")![0]!.GetValue<double>();
        }

        public Task<DumpWorldResult> DumpCubeAsync()
        {
            return Client.AskAsync<DumpWorld, DumpWorldResult>(DumpWorld.MessageType, new DumpWorld { Guid = CubeGuid });
        }

        // GUID を渡した問い合わせは、見つからないと数を返さない。数は、GUID を渡さずに聞く。
        public async Task<int> EntityCountAsync()
        {
            return (await Client.AskAsync<DumpWorld, DumpWorldResult>(DumpWorld.MessageType, new DumpWorld())).EntityCount;
        }

        // B は 3 個で、Cube が無い。
        public async Task WaitForSceneBAsync()
        {
            var deadline = DateTime.UtcNow + s_wait;
            var count = -1;
            var found = true;
            while (DateTime.UtcNow < deadline)
            {
                count = await EntityCountAsync();
                found = (await DumpCubeAsync()).Found;
                if (count == 3 && !found)
                {
                    return;
                }
                await Task.Delay(50);
            }
            throw new TimeoutException(
                $"{s_wait.TotalSeconds} 秒以内に、B へ切り替わらなかった（数 {count}、Cube {found}）\n" + LastLogLines());
        }

        public async Task<DumpWorldResult> WaitForCubeAsync(Func<DumpWorldResult, bool> condition, string what)
        {
            var deadline = DateTime.UtcNow + s_wait;
            DumpWorldResult? last = null;
            while (DateTime.UtcNow < deadline)
            {
                last = await DumpCubeAsync();
                if (condition(last))
                {
                    return last;
                }
                await Task.Delay(50);
            }
            throw new TimeoutException(
                $"{s_wait.TotalSeconds} 秒以内に、ランタイムのワールドが条件を満たさなかった: {what}"
                + $"（数 {last?.EntityCount}、Cube {last?.Found}、{last?.Components?["Transform"]?.ToJsonString()}）\n"
                + LastLogLines());
        }

        // 止めて、停止の全体送りと、そのあとの digest の一致を待つ。
        public async Task StopAsync(int appliedBefore)
        {
            int resultsBefore;
            lock (_gate)
            {
                resultsBefore = _results.Count;
            }
            Playback.PlayCommand.Execute(null);
            await WaitUntilAsync(() => { lock (_gate) { return _applied.Skip(appliedBefore).Contains(SyncReason.PlayStop); } }, "停止の全体送り（PlayStop）");
            Assert.Equal(PlaybackViewModel.Stopped, Playback.State);
            await WaitUntilAsync(() => { lock (_gate) { return _results.Skip(resultsBefore).Any(result => result.Match); } }, "停止の直後の digest の一致");
            lock (_gate)
            {
                Assert.DoesNotContain(_results.Skip(resultsBefore), result => !result.Match);
                Assert.DoesNotContain(SyncReason.DigestMismatch, _applied);
            }
        }

        public void Dispose()
        {
            _inspector.Dispose();
            _edits.Dispose();
            Client.Dispose();
            _router.Dispose();
            Session.Dispose();
            _manager.Dispose();
            _project.Dispose();
        }
    }

    private static bool HasX(DumpWorldResult result, double x)
    {
        return result.Found
            && result.Components?["Transform"]?["localPosition"] is JsonArray position
            && Math.Abs(position[0]!.GetValue<double>() - x) < 1e-4;
    }

    private static async Task PlayAsync(Rig rig)
    {
        rig.Playback.PlayCommand.Execute(null);
        await WaitUntilAsync(() => rig.Playback.State == PlaybackViewModel.Playing, "再生の確認（PlayStateChanged）");
    }

    [Fact]
    public async Task PlaySceneSwitch_KeepsPlaying_AndStopRestoresTheScene()
    {
        using var rig = new Rig("B", windowed: false);
        await rig.ConnectAsync();
        var appliedBefore = rig.AppliedCount;

        await PlayAsync(rig);
        await rig.WaitForSceneBAsync();

        // 切り替えたシーンに無いエンティティへの編集は、断らずに捨てる。
        rig.CommitCubeX(7);
        await Task.Delay(1000);
        Assert.Equal(PlaybackViewModel.Playing, rig.Playback.State);
        Assert.Equal(SyncState.Synced, rig.Session.State);
        Assert.Equal(appliedBefore, rig.AppliedCount);
        Assert.Equal(3, await rig.EntityCountAsync());
        Assert.False((await rig.DumpCubeAsync()).Found);

        await rig.StopAsync(appliedBefore);
        await rig.WaitForCubeAsync(result => result.EntityCount == 2 && HasX(result, 7), "停止のあとの編集中のシーン");
    }

    [Fact]
    public async Task PlaySceneSwitch_ReloadsTheUnsavedStartScene()
    {
        using var rig = new Rig("A", windowed: false);
        await rig.ConnectAsync();
        var appliedBefore = rig.AppliedCount;

        await PlayAsync(rig);
        rig.CommitCubeX(7);
        Assert.Equal(7, rig.EditorCubeX(), 4);
        await Task.Delay(1000);

        // 読み直すのは、再生を始めたときの中身（保存していない x = 5）。ファイルの 1 でも、再生中の編集の 7 でもない。
        await rig.WaitForCubeAsync(result => HasX(result, 5), "再生を始めたときの中身での読み直し");
        Assert.Equal(appliedBefore, rig.AppliedCount);

        await rig.StopAsync(appliedBefore);
        await rig.WaitForCubeAsync(result => result.EntityCount == 2 && HasX(result, 7), "停止のあとの編集中のシーン");
    }

    [GpuDesktopFact]
    public async Task PlaySceneSwitch_WindowedRuntime_ReadsProfilesAndDiscardsPatches()
    {
        using var rig = new Rig("B", windowed: true);
        await rig.ConnectAsync();
        var appliedBefore = rig.AppliedCount;

        // 切り替えたシーンだけが使う Profile は、ファイルから引く。
        await PlayAsync(rig);
        await rig.WaitForSceneBAsync();
        await WaitUntilAsync(() => rig.BrokenProfileWarnings == 1, "壊れた Profile の警告（1 回目の再生）");

        // 別のシーンへの編集と、どのシーンの物か分からない編集は、断らずに捨てる。
        foreach (var (guid, path) in new[] { (SceneAGuid, "RenderSettings.m_Unknown"), (UnknownGuid, "RenderSettings.m_AmbientIntensity") })
        {
            rig.Session.Send(Envelope.Create(
                EnvelopeKind.Command, DocPatch.MessageType, new DocPatch { Guid = guid, Path = path, Value = JsonValue.Create(5) }));
        }
        await Task.Delay(1000);
        Assert.Equal(PlaybackViewModel.Playing, rig.Playback.State);
        Assert.Equal(SyncState.Synced, rig.Session.State);
        Assert.Equal(appliedBefore, rig.AppliedCount);
        Assert.Equal(3, await rig.EntityCountAsync());
        // 読めなかったことは覚えるので、警告は増えない。
        Assert.Equal(1, rig.BrokenProfileWarnings);

        // 再生し直すと、ファイルを読み直す。
        await rig.StopAsync(appliedBefore);
        // 停止しただけでは、読み直さない。読み直すのは、次の再生。
        Assert.Equal(1, rig.BrokenProfileWarnings);
        await PlayAsync(rig);
        await WaitUntilAsync(() => rig.BrokenProfileWarnings == 2, "壊れた Profile の警告（2 回目の再生）");
    }

    // エディタにつないだランタイムでも、Animator の動きをプロジェクトから引く。
    [GpuDesktopFact]
    public async Task PlayAnimator_WindowedRuntime_UsesTheAnimationLibrary()
    {
        using var rig = new Rig("B", windowed: true);
        await rig.ConnectAsync();

        await PlayAsync(rig);
        await rig.WaitForSceneBAsync();

        await WaitUntilAsync(() => rig.CountLogLines(UnknownClipWarning) > 0, "GUID の表に無い動きの警告");
        await Task.Delay(500);
        Assert.Equal(1, rig.CountLogLines(UnknownClipWarning));
    }

    // 再生中に書き換えた .controller を、ランタイムが読み直す。描くランタイムで行う（ファイルの変更は、描くときだけ見るため）。
    [GpuDesktopFact]
    public async Task PlayAnimator_WindowedRuntime_ReloadsTheController()
    {
        using var rig = new Rig("B", windowed: true);
        await rig.ConnectAsync();

        await PlayAsync(rig);
        await rig.WaitForSceneBAsync();
        await WaitUntilAsync(() => rig.CountLogLines(ControllerPath) > 0, "状態が無い Controller の警告");
        await Task.Delay(500);
        Assert.Equal(1, rig.CountLogLines(ControllerPath));

        // ファイルの監視が 1 回の書き込みを 2 回に分けて知らせても通るように、増えたことだけを見る。
        var before = rig.CountLogLines(ControllerPath + ":");
        rig.WriteController("[broken");
        await WaitUntilAsync(() => rig.CountLogLines(ControllerPath + ":") > before, "読み直しに失敗したエラー");
        Assert.Equal(PlaybackViewModel.Playing, rig.Playback.State);
    }
}

using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Debugger;

// GPU を使う本物の Runtime.exe で確かめる。ゲーム画面に重ねた Rendering Debugger で値を変えると、
// エディタの DebugSetWidget で変えたときと同じ登録の値が変わる。
// 実行ファイルに DummyDebugPanel は登録されていないので、Lighting パネルの view（Enum）を使う。表示したときのフォーカスは、
// 名前の順で最初の、操作できる要素を持つパネル（Display Stats は読み取りだけなので Lighting）に置かれる。
public sealed class DebugOverlayIntegrationTests
{
    private const int GameViewId = 1;
    private const int Width = 800;
    private const int Height = 600;
    private const int KeyBackspace = 0x08;
    private const int KeyTab = 0x09;
    private const int KeySpace = 0x20;
    private const int KeyDown = 0x28;
    private const string Changed = "Lighting Only";

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    private sealed class Run : IDisposable
    {
        private readonly TestParentWindow _parent;
        private readonly RuntimeConnectionManager _manager;
        private readonly SyncSession _session;

        public RuntimeQueryClient Client { get; }

        private Run(TestParentWindow parent, RuntimeConnectionManager manager, SyncSession session, RuntimeQueryClient client)
        {
            _parent = parent;
            _manager = manager;
            _session = session;
            Client = client;
        }

        public static async Task<Run> StartAsync(string projectDir)
        {
            var parent = TestParentWindow.Create();
            var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--test-mode", "--project-dir", projectDir]);
            var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
                BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
            var session = new SyncSession(manager.Channel, new SceneDocument(), schema, null, TimeProvider.System, new SyncSessionOptions());
            manager.AttachSync(session);
            var client = new RuntimeQueryClient(manager.Channel);
            var run = new Run(parent, manager, session, client);
            manager.Start();
            await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
            client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach
            {
                ViewId = GameViewId,
                ParentHwnd = parent.Handle.ToInt64(),
                Width = Width,
                Height = Height,
                Dpi = 96,
                Kind = "game",
            });
            await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, message => message.ViewId == GameViewId, s_wait);
            client.Send(EnvelopeKind.Command, DebugSubscribe.MessageType, new DebugSubscribe { Panels = ["Lighting"], Hz = 10 });
            return run;
        }

        public Task<DebugValues> WaitForViewAsync(string expected) =>
            Client.WaitForEventAsync<DebugValues>(
                DebugValues.MessageType, values => ReadView(values) == expected, s_wait);

        public void Dispose()
        {
            Client.Dispose();
            _session.Dispose();
            _manager.Dispose();
            _parent.Dispose();
        }
    }

    private static string? ReadView(DebugValues values) =>
        values.Values?["Lighting"]?["view"]?.GetValue<string>();

    private static InputEventMessage Key(InputEventKind kind, int key, bool ctrl = false, bool shift = false) =>
        new() { Kind = kind, Key = key, Ctrl = ctrl, Shift = shift };

    [GpuDesktopFact]
    public async Task ChangingAValueFromTheOverlayChangesTheSameRegisteredValueAsTheEditor()
    {
        using var project = TempFolder.Create();

        // 1 回目: オーバーレイを Ctrl+Backspace で出し、キーボードだけで Lighting の view を None から Lighting Only にする。
        string? overlayView;
        using (var run = await Run.StartAsync(project.Path))
        {
            var client = run.Client;
            await run.WaitForViewAsync("None");

            // ImGui はキーの押下と離しを別のフレームで受けるので、メッセージを分けて、間を空ける。離しでは修飾キーも離す（Ctrl+Tab のウィンドウ切り替えは Ctrl を離したときに決まる）。
            async Task Press(int key, bool ctrl = false, bool shift = false)
            {
                client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput
                {
                    ViewId = GameViewId,
                    Events = [Key(InputEventKind.KeyDown, key, ctrl, shift)],
                });
                await Task.Delay(150);
                client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput
                {
                    ViewId = GameViewId,
                    Events = [Key(InputEventKind.KeyUp, key)],
                });
                await Task.Delay(150);
            }

            await Press(KeyBackspace, ctrl: true);
            var shown = await client.WaitForEventAsync<DebugOverlayChanged>(
                DebugOverlayChanged.MessageType, message => message.Visible, s_wait);
            Assert.Equal(GameViewId, shown.ViewId);

            // 最初にフォーカスが置かれるのは操作できる要素を持つ最初のパネル（GI）。初めて出したときは、ウィンドウを作るのと同じフレームで
            // フォーカスするので、ウィンドウの切り替えの順は作った順（名前の順）のまま、GI の次が Lighting になる。Ctrl+Shift+Tab で Lighting に移す。
            await Press(KeyTab, ctrl: true, shift: true);
            // 切り替えたウィンドウでは、最初の操作できる要素（view の Combo）にフォーカスが置かれるので、Tab は押さない。
            await Press(KeySpace); // Combo を開く（今の None にフォーカスがある）
            await Press(KeyDown); // Lighting Only に移る
            await Press(KeySpace); // 選ぶ
            overlayView = ReadView(await run.WaitForViewAsync(Changed));
        }

        // 2 回目: 起動し直し、エディタと同じ DebugSetWidget で同じ値にする。
        using (var run = await Run.StartAsync(project.Path))
        {
            var client = run.Client;
            await run.WaitForViewAsync("None");
            var panels = await client.AskAsync<DebugGetPanels, DebugGetPanelsResult>(DebugGetPanels.MessageType, new DebugGetPanels());
            client.Send(EnvelopeKind.Command, DebugSetWidget.MessageType, new DebugSetWidget
            {
                Panel = "Lighting",
                Widget = "view",
                Revision = panels.Revision,
                Value = JsonValue.Create(Changed),
            });
            var editorView = ReadView(await run.WaitForViewAsync(Changed));
            Assert.Equal(editorView, overlayView);
        }
    }
}

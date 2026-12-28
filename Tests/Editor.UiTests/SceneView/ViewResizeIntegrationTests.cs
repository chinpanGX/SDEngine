using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// ランタイム画像の Scene View 表示（L2。GPU と Debug Layer を有効にした本物の Runtime.exe）。
// GPU が無い環境では、理由付きで SKIP になる。エディタの代わりに、テストが親のウィンドウを持ち、ViewAttach、ViewResize、QueryView を送る。
public sealed class ViewResizeIntegrationTests
{
    private static readonly TimeSpan s_connectedWithin = TimeSpan.FromSeconds(60);

    // パネルの大きさ（DIP）は偶数にして、丸めに頼らない（丸めそのものは ViewModel の L1 で確かめる。作業の計画の決めたこと 3）。
    private static (int Width, int Height) PanelSize(int index) => (2 * (60 + (index * 37 % 400)), 2 * (40 + (index * 53 % 300)));

    [GpuDesktopFact]
    public async Task QueryView_MatchesThePanelSizeTimesTheDpiScale_AndTheDebugLayerStaysQuiet()
    {
        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", .. RuntimeExe.DataArguments]);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);

        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach
        {
            ParentHwnd = parent.Handle.ToInt64(),
            Width = 800,
            Height = 600,
            Dpi = 96,
        });
        var ready = await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, TimeSpan.FromSeconds(20));
        Assert.Equal((800, 600), (ready.Width, ready.Height));

        foreach (var dpi in new[] { 96, 144 })
        {
            for (var index = 0; index < 50; index++)
            {
                var (dipWidth, dipHeight) = PanelSize(index);
                var width = dipWidth * dpi / 96;
                var height = dipHeight * dpi / 96;
                client.Send(EnvelopeKind.Command, ViewResize.MessageType, new ViewResize { Width = width, Height = height, Dpi = dpi });

                var answer = await client.AskAsync<QueryView, QueryViewResult>(QueryView.MessageType, new QueryView());

                Assert.True(answer.Attached);
                Assert.Equal((width, height), (answer.Width, answer.Height));
            }
        }

        // 最後の大きさを描いたあとの Stats で、Debug Layer が有効で、エラーが 0。途中の Stats もすべて 0。
        var final = await client.WaitForEventAsync<Stats>(Stats.MessageType, stats => stats.DebugLayerEnabled, TimeSpan.FromSeconds(10));
        await Task.Delay(500);
        var all = client.Events<Stats>(Stats.MessageType);
        Assert.True(final.DebugLayerEnabled);
        Assert.All(all, stats => Assert.Equal(0, stats.DebugLayerErrorCount));
        Assert.Empty(client.Events<ViewLost>(ViewLost.MessageType));
    }

    [GpuDesktopFact]
    public async Task ViewDetach_AnswersAttachedFalse_AndTheRuntimeKeepsRunning()
    {
        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", .. RuntimeExe.DataArguments]);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);

        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach { ParentHwnd = parent.Handle.ToInt64(), Width = 400, Height = 300 });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, TimeSpan.FromSeconds(20));
        client.Send(EnvelopeKind.Command, ViewDetach.MessageType, new ViewDetach());

        var answer = await client.AskAsync<QueryView, QueryViewResult>(QueryView.MessageType, new QueryView());

        Assert.False(answer.Attached);
        Assert.Equal((0, 0), (answer.Width, answer.Height));
        // つなぎ直せる。
        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach { ParentHwnd = parent.Handle.ToInt64(), Width = 500, Height = 350 });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, ready => ready.Width == 500, TimeSpan.FromSeconds(20));
    }

    [GpuDesktopFact]
    public async Task ViewLost_IsSentWhenTheParentDisappearsFirst()
    {
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", .. RuntimeExe.DataArguments]);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);

        var parent = TestParentWindow.Create();
        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach { ParentHwnd = parent.Handle.ToInt64(), Width = 400, Height = 300 });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, TimeSpan.FromSeconds(20));

        parent.Dispose();

        var lost = await client.WaitForEventAsync<ViewLost>(ViewLost.MessageType, _ => true, TimeSpan.FromSeconds(10));
        Assert.Equal("ParentLost", lost.Reason);
        // 親が消えても、ランタイムは動き続ける（問い合わせに答える）。
        var answer = await client.AskAsync<QueryView, QueryViewResult>(QueryView.MessageType, new QueryView());
        Assert.False(answer.Attached);
    }

    [GpuDesktopFact]
    public async Task TheChildWindow_HasAnOleDropTarget()
    {
        // 別プロセスの子ウィンドウに OLE のドロップ先が登録されていることを確かめる。DropOnView がエディタの受け手に届くことは、
        // 下の TheDropOnTheChildWindow_ReachesTheEditorSideAsDropOnView で確かめる。実際のドラッグは最後の人の確認（L3）。
        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", .. RuntimeExe.DataArguments]);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);
        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach { ParentHwnd = parent.Handle.ToInt64(), Width = 400, Height = 300 });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, TimeSpan.FromSeconds(20));

        var child = NativeWindows.FindChild(parent.Handle, "SDEngine.Window");

        Assert.NotEqual(IntPtr.Zero, child);
        Assert.True(NativeWindows.HasOleDropTarget(child), "子ウィンドウに OLE のドロップ先が登録されていない");
    }

    [GpuDesktopFact]
    public async Task AClickAndCtrlZOnTheChildWindow_SendViewFocusThenShortcut()
    {
        // 実際のカーソルとキーボードは奪うので使わない。子ウィンドウへ WM_LBUTTONDOWN/UP と WM_KEYDOWN を直接送る。
        // Ctrl の判定は GetKeyState に頼らず、ランタイムのテスト用の入口（SDENGINE_TEST_INPUT_HOOK）で「modifiers ctrl」と差し替える。
        var previous = Environment.GetEnvironmentVariable(TestInputHookVariable);
        Environment.SetEnvironmentVariable(TestInputHookVariable, "1");
        try
        {
            using var parent = TestParentWindow.Create();
            using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", .. RuntimeExe.DataArguments]);
            using var client = new RuntimeQueryClient(manager.Channel);
            manager.Start();
            await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);
            client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach { ParentHwnd = parent.Handle.ToInt64(), Width = 400, Height = 300 });
            await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, TimeSpan.FromSeconds(20));
            var child = NativeWindows.FindChild(parent.Handle, "SDEngine.Window");

            NativeWindows.PostLeftClickAtCenter(child);
            await client.WaitForEventAsync<ViewFocus>(ViewFocus.MessageType, focus => focus.Focused, TimeSpan.FromSeconds(10));
            Assert.True(NativeWindows.SendCopyData(child, TestInputCopyDataId, "modifiers ctrl"), "子ウィンドウがテスト用の入口を受け取らなかった");
            NativeWindows.PostKeyDown(child, 'Z');

            var shortcut = await client.WaitForEventAsync<Shortcut>(Shortcut.MessageType, _ => true, TimeSpan.FromSeconds(10));
            Assert.Equal("Ctrl+Z", shortcut.Chord);
            // ViewFocus が先（届いた順）。
            var types = client.EventTypesInOrder();
            Assert.True(types.IndexOf(ViewFocus.MessageType) < types.IndexOf(Shortcut.MessageType), string.Join(",", types));
        }
        finally
        {
            Environment.SetEnvironmentVariable(TestInputHookVariable, previous);
        }
    }

    [GpuDesktopFact]
    public async Task ZWithoutCtrl_IsNotForwardedAsAShortcut()
    {
        // 修飾キーの状態を差し替えられる入口があるので、Ctrl が押されていない Z は転送しないことも、WM_KEYDOWN で確かめる。
        var previous = Environment.GetEnvironmentVariable(TestInputHookVariable);
        Environment.SetEnvironmentVariable(TestInputHookVariable, "1");
        try
        {
            using var parent = TestParentWindow.Create();
            using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", .. RuntimeExe.DataArguments]);
            using var client = new RuntimeQueryClient(manager.Channel);
            manager.Start();
            await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);
            client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach { ParentHwnd = parent.Handle.ToInt64(), Width = 400, Height = 300 });
            await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, TimeSpan.FromSeconds(20));
            var child = NativeWindows.FindChild(parent.Handle, "SDEngine.Window");

            // SendMessage（修飾キーの差し替え）は、先に PostMessage した WM_KEYDOWN より先に処理されるので、1 つずつ受け取ってから次へ進む。
            Assert.True(NativeWindows.SendCopyData(child, TestInputCopyDataId, "modifiers ctrl"));
            NativeWindows.PostKeyDown(child, 'Z');
            await client.WaitForEventAsync<Shortcut>(Shortcut.MessageType, _ => true, TimeSpan.FromSeconds(10));

            Assert.True(NativeWindows.SendCopyData(child, TestInputCopyDataId, "modifiers shift"));
            NativeWindows.PostKeyDown(child, 'Z');
            Thread.Sleep(1000);
            // Ctrl の 1 回だけが届き、Shift だけの Z は転送されない。
            Assert.Equal(1, client.EventTypesInOrder().Count(type => type == Shortcut.MessageType));
        }
        finally
        {
            Environment.SetEnvironmentVariable(TestInputHookVariable, previous);
        }
    }

    [GpuDesktopFact]
    public async Task TheDropOnTheChildWindow_ReachesTheEditorSideAsDropOnView()
    {
        // 実際のドラッグはカーソルを奪うので使わない。ランタイムのテスト用の入口（環境変数 SDENGINE_TEST_INPUT_HOOK で有効になる。子ウィンドウへ
        // WM_COPYDATA で「drop <guid> <x> <y>」を送る）で、OLE のドロップを受けたときと同じ経路（on_drop → DropOnView の送信）を起こす。
        // OLE のデータの取り出し（GUID の形式）は C++ の ViewDropTargetTests で確かめる。
        const string guid = "0123456789abcdef0123456789abcdef";
        var previous = Environment.GetEnvironmentVariable(TestInputHookVariable);
        Environment.SetEnvironmentVariable(TestInputHookVariable, "1");
        try
        {
            using var parent = TestParentWindow.Create();
            using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", .. RuntimeExe.DataArguments]);
            using var client = new RuntimeQueryClient(manager.Channel);
            manager.Start();
            await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);
            client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach { ParentHwnd = parent.Handle.ToInt64(), Width = 400, Height = 300 });
            await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, TimeSpan.FromSeconds(20));
            var child = NativeWindows.FindChild(parent.Handle, "SDEngine.Window");
            Assert.NotEqual(IntPtr.Zero, child);

            Assert.True(NativeWindows.SendCopyData(child, TestInputCopyDataId, $"drop {guid} 123 45"), "子ウィンドウがテスト用の入口を受け取らなかった");

            var drop = await client.WaitForEventAsync<DropOnView>(DropOnView.MessageType, _ => true, TimeSpan.FromSeconds(10));
            Assert.Equal(guid, drop.Guid);
            Assert.Equal((123, 45), (drop.X, drop.Y));
            Assert.Equal(SceneViewViewModel.SceneViewId, drop.ViewId);
        }
        finally
        {
            Environment.SetEnvironmentVariable(TestInputHookVariable, previous);
        }
    }

    private const string TestInputHookVariable = "SDENGINE_TEST_INPUT_HOOK";
    private const uint TestInputCopyDataId = 0x49544453;
}

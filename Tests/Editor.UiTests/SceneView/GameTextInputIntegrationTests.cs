using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// GPU を使う本物の Runtime.exe で確かめる。Game View の子ウィンドウに送った文字が、再生中だけランタイムに届く。
// 本物のキーボードは使わず、子ウィンドウに WM_CHAR を送る。ランタイムは、--test-mode のときだけ、届いた文字をログに書く。
public sealed class GameTextInputIntegrationTests
{
    private const int GameViewId = 1;
    private const int Width = 800;
    private const int Height = 600;
    private const string SentToNewWindow = "文字の入力の頼みを新しい窓に渡した";

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);
    private static readonly TimeSpan s_logWait = TimeSpan.FromSeconds(10);

    [GpuDesktopFact]
    public async Task TextPostedToTheGameViewReachesThePlayingRuntime()
    {
        using var project = TempFolder.Create();
        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--test-mode", "--project-dir", project.Path]);
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        using var session = new SyncSession(manager.Channel, new SceneDocument(), schema, null, TimeProvider.System, new SyncSessionOptions());
        manager.AttachSync(session);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        AttachGameView(client, parent);
        await WaitUntilAsync(() => client.Events<ViewReady>(ViewReady.MessageType).Count >= 1, s_wait, "ViewReady が届かなかった");
        var child = NativeWindows.FindChild(parent.Handle, "SDEngine.Window");
        Assert.NotEqual(IntPtr.Zero, child);

        // 停止中の文字は届かない。x のあとに 2 回押し、フォーカスの知らせが 3 件届くまで待つ。
        // 1 回押すと 1 件か 2 件出るので、3 件目は必ず x よりあとに積まれる。x を停止中のフレームで取り出させるため。
        NativeWindows.PostLeftClickAtCenter(child);
        NativeWindows.PostChar(child, 'x');
        NativeWindows.PostLeftClickAtCenter(child);
        NativeWindows.PostLeftClickAtCenter(child);
        await WaitUntilAsync(
            () => client.Events<ViewFocus>(ViewFocus.MessageType).Count(focus => focus.Focused && focus.ViewId == GameViewId) >= 3,
            s_wait, "Game View のフォーカスの知らせが 3 件届かなかった");

        client.Send(EnvelopeKind.Command, SetPlayState.MessageType, new SetPlayState { State = "playing" });
        await client.WaitForEventAsync<PlayStateChanged>(PlayStateChanged.MessageType, changed => changed.State == "playing", s_wait);

        // 再生中の文字は届く。サロゲート ペアは 1 字になり、Backspace は文字にならない。
        NativeWindows.PostLeftClickAtCenter(child);
        NativeWindows.PostChar(child, 'あ');
        NativeWindows.PostChar(child, 0xD842);
        NativeWindows.PostChar(child, 0xDFB7);
        NativeWindows.PostChar(child, 0x08);
        await WaitUntilAsync(
            () => CountLog(client, "text: あ") >= 1 && CountLog(client, "text: 𠮷") >= 1,
            s_logWait, () => "再生中に送った文字のログが出なかった。ランタイムのログの終わり:" + Environment.NewLine + LogTail(client));
        Assert.Equal(1, CountLog(client, "text: あ"));
        Assert.Equal(1, CountLog(client, "text: 𠮷"));
        Assert.Equal(0, CountLog(client, "text: x"));
        // ほかの文字（分かれたサロゲート、Backspace）は無い。
        Assert.Equal(2, CountLog(client, "text: "));
        Assert.Equal(1, CountLog(client, SentToNewWindow));

        // Game View を付け直すと、子ウィンドウが替わる。頼みを、新しい窓に送り直す。
        client.Send(EnvelopeKind.Command, ViewDetach.MessageType, new ViewDetach { ViewId = GameViewId });
        AttachGameView(client, parent);
        await WaitUntilAsync(() => client.Events<ViewReady>(ViewReady.MessageType).Count >= 2, s_wait, "付け直しの ViewReady が届かなかった");
        await WaitUntilAsync(() => CountLog(client, SentToNewWindow) >= 2, s_logWait, "付け直した窓に、頼みを送り直さなかった");
        Assert.Equal(2, CountLog(client, SentToNewWindow));
    }

    private static void AttachGameView(RuntimeQueryClient client, TestParentWindow parent)
    {
        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach
        {
            ViewId = GameViewId,
            ParentHwnd = parent.Handle.ToInt64(),
            Width = Width,
            Height = Height,
            Dpi = 96,
            Kind = "game",
        });
    }

    // ログの分類（[Input]）は、本文の頭に付くことも、別の欄に入ることもある。どちらでも同じ形にして数える。
    private static int CountLog(RuntimeQueryClient client, string text) =>
        client.Events<LogBatch>(LogBatch.MessageType).SelectMany(batch => batch.Entries)
            .Select(entry => entry.Message.StartsWith('[') ? entry.Message : $"[{entry.Category}] {entry.Message}")
            .Count(line => line.Contains(text, StringComparison.Ordinal));

    private static Task WaitUntilAsync(Func<bool> condition, TimeSpan timeout, string message) =>
        WaitUntilAsync(condition, timeout, () => message);

    // 失敗の原因を追えるように、ランタイムのログの終わりを添える。
    private static string LogTail(RuntimeQueryClient client) =>
        string.Join(Environment.NewLine, client.Events<LogBatch>(LogBatch.MessageType).SelectMany(batch => batch.Entries)
            .Select(entry => $"[{entry.Level}] {entry.Category}: {entry.Message}").TakeLast(30));

    private static async Task WaitUntilAsync(Func<bool> condition, TimeSpan timeout, Func<string> message)
    {
        var deadline = DateTime.UtcNow + timeout;
        while (DateTime.UtcNow < deadline)
        {
            if (condition())
            {
                return;
            }
            await Task.Delay(20);
        }
        throw new TimeoutException(message());
    }
}

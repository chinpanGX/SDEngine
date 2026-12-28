using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.GameView;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Playback;

// 再生中の色は枠だけに付き、映像には付かない。本物の Runtime.exe で、停止中と一時停止中の画像を画像テストの許容値で比べる。
// GPU が無い環境では、理由付きで SKIP になる。
public sealed class PlayFrameCaptureUiTests
{
    private const int Width = 800;
    private const int Height = 600;
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(60);
    private static readonly int[] s_views = [SceneViewViewModel.SceneViewId, GameViewViewModel.GameViewId];

    [GpuDesktopFact]
    public async Task PausedImagesMatchStoppedImages()
    {
        var root = BuildOutput.RepositoryRoot;
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(root, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        new SceneSerializer(schema).Load(Path.Combine(BuildOutput.DemoProject, "Assets", "VisualTests", "sample", "no_effect.off.scene"), scene);

        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", .. RuntimeExe.DataArguments]);
        using var session = new SyncSession(manager.Channel, scene, schema, null, TimeProvider.System);
        manager.AttachSync(session);
        using var router = new RuntimeEventRouter(session);
        using var client = new RuntimeQueryClient(session);
        var playback = new PlaybackViewModel(session);
        playback.Attach(router);
        playback.AttachSync(session);
        var sceneView = new SceneViewViewModel(new SelectionService(), session);
        sceneView.Attach(router, new NoFocus());
        sceneView.OnHostReady(parent.Handle.ToInt64(), Width, Height, 96);
        var gameView = new GameViewViewModel(session);
        gameView.OnPanelSizeChanged(Width, Height); // 無いと ViewAttach を送らない
        gameView.OnHostReady(parent.Handle.ToInt64(), Width, Height, 96);

        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        foreach (var view in s_views)
        {
            await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, ready => ready.ViewId == view, s_wait);
        }

        var evidence = Path.Combine(BuildOutput.BuildRoot, "play-frame");
        Directory.CreateDirectory(evidence);
        string PngPath(int view, string state) => Path.Combine(evidence, $"view{view}-{state}.png");

        Assert.Equal(PlaybackViewModel.Stopped, playback.State);
        await CaptureBothAsync("stopped");
        playback.PlayCommand.Execute(null);
        await WaitForPlayStateAsync(PlaybackViewModel.Playing);
        playback.PauseCommand.Execute(null);
        await WaitForPlayStateAsync(PlaybackViewModel.Paused);
        await CaptureBothAsync("paused");
        Assert.Equal(PlaybackViewModel.Paused, playback.State);

        var tolerance = PngDiff.LoadImageTestTolerance();
        var results = s_views.Select(view => (View: view, Diff: PngDiff.Compare(PngPath(view, "stopped"), PngPath(view, "paused")))).ToList();
        File.WriteAllLines(Path.Combine(evidence, "diff.txt"), results.Select(item => $"view{item.View}: {item.Diff.Describe(tolerance)}"));
        Assert.All(results, item => Assert.True(PngDiff.IsWithin(item.Diff, tolerance), $"view{item.View}: {item.Diff.Describe(tolerance)}"));

        async Task CaptureBothAsync(string state)
        {
            foreach (var view in s_views)
            {
                var path = PngPath(view, state);
                File.Delete(path); // 前の実行の画像を比べない
                var result = await client.AskAsync<CaptureFrame, CaptureFrameResult>(
                    CaptureFrame.MessageType,
                    new CaptureFrame { ViewId = view, Path = path, EditorOverlay = false, SettleFrames = 18 },
                    s_wait);
                Assert.True(result.Written, result.Error);
            }
        }

        async Task WaitForPlayStateAsync(string state)
        {
            var deadline = DateTime.UtcNow + s_wait;
            while (playback.State != state)
            {
                Assert.True(DateTime.UtcNow < deadline, $"{state} にならない。今の状態: {playback.State}");
                await Task.Delay(20);
            }
        }
    }

    private sealed class NoFocus : IEditorFocus
    {
        public void ReleaseFocus()
        {
        }
    }
}

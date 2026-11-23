using System.Globalization;
using System.Numerics;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Connection;

// FR-EDT-15 の受け入れ条件 3 の後半（L2-i）。GPU と Debug Layer を有効にした本物の Runtime.exe で、終了前と再起動後の画像を
// CaptureFrame{editorOverlay: false}（D-EDT-16）で書いて、PngDiff が D-TST-04 の画像テストの許容値で比べる。
// カメラは、エディタが再起動後の ViewAttach のあとに SetViewCamera で終了前のカメラに戻す（D-EDT-21。SceneViewViewModel の送り直しを使う）。
// GPU が無い環境では、理由付きで SKIP になる。
public sealed class RuntimeRestartImageTests : IDisposable
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(60);

    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-restart-it-" + System.Guid.NewGuid().ToString("N"));

    public RuntimeRestartImageTests()
    {
        Directory.CreateDirectory(_folder);
    }

    public void Dispose()
    {
        try
        {
            Directory.Delete(_folder, recursive: true);
        }
        catch (IOException)
        {
        }
        catch (UnauthorizedAccessException)
        {
        }
    }

    private sealed class NoFocus : IEditorFocus
    {
        public void ReleaseFocus()
        {
        }
    }

    [GpuDesktopFact]
    public async Task ImageAfterRestart_MatchesImageBeforeKill()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        new SceneSerializer(schema).Load(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "test_primitives.scene"), scene);

        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, "--debug-layer");
        using var session = new SyncSession(manager.Channel, scene, schema, null, TimeProvider.System);
        manager.AttachSync(session);
        using var router = new RuntimeEventRouter(session);
        using var client = new RuntimeQueryClient(session);
        var sceneView = new SceneViewViewModel(new SelectionService(), session);
        sceneView.Attach(router, new NoFocus());
        sceneView.OnHostReady(parent.Handle.ToInt64(), 800, 600, 96);

        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        await WaitForViewReadyAsync(client, 1);

        // 既定とは違うカメラに動かし、ランタイムがそれを報告する（エディタの記録に入る）まで待つ。
        var pivot = new Vector3(0.5f, 0.25f, 0f);
        var rotation = Quaternion.CreateFromYawPitchRoll(30f * MathF.PI / 180f, 20f * MathF.PI / 180f, 0f);
        const float distance = 7f;
        client.Send(EnvelopeKind.Command, SetViewCamera.MessageType, new SetViewCamera
        {
            Position = ViewCameraState.WriteVector3(pivot - (Forward(rotation) * distance)),
            Rotation = ViewCameraState.WriteQuaternion(rotation),
            Speed = 3f,
            Distance = distance,
        });
        var before = await WaitForCameraAsync(client, camera => Math.Abs(camera.Distance - distance) < 1e-3f);
        // エディタの記録（ViewCamera のイベント）にも、このカメラが入るまで待つ（再起動のあとの送り直しの元になる）。
        await WaitForAsync(
            () => sceneView.CameraState.LastCamera(SceneViewViewModel.SceneViewId) is { } known && Math.Abs(known.Distance - distance) < 1e-3f,
            "エディタの記録にカメラが入らない");

        var beforePng = Path.Combine(_folder, "before.png");
        await CaptureAsync(client, beforePng);

        // 強制終了 → ボタン（RestartCommand）→ Connected。ViewAttach のあとの SetViewCamera は、SceneViewViewModel が送る。
        manager.Process!.Kill();
        await manager.WaitForStateAsync(ConnectionState.Stopped, TimeSpan.FromSeconds(10));
        manager.RestartCommand.Execute(null);
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        await WaitForViewReadyAsync(client, 2);

        // 送り直しが済んで、終了前のカメラに戻ったのを、QueryViewCamera で待つ（D-EDT-21）。
        var after = await WaitForCameraAsync(client, camera =>
            Math.Abs(camera.Distance - distance) < 1e-3f && Vector3.Distance(camera.Pivot, before.Pivot) < 1e-3f);
        Assert.True(Vector3.Distance(after.Pivot, before.Pivot) < 1e-3f, $"注視点が戻っていない: {before.Pivot} と {after.Pivot}");
        var afterPng = Path.Combine(_folder, "after.png");
        await CaptureAsync(client, afterPng);

        var tolerance = PngDiff.LoadImageTestTolerance();
        var result = PngDiff.Compare(beforePng, afterPng);

        // 証拠: 2 枚の画像と誤差の値を、Build/runtime-restart/ に残す。
        var evidence = Path.Combine(BuildOutput.RepositoryRoot, "Build", "runtime-restart");
        Directory.CreateDirectory(evidence);
        File.Copy(beforePng, Path.Combine(evidence, "before.png"), overwrite: true);
        File.Copy(afterPng, Path.Combine(evidence, "after.png"), overwrite: true);
        var line = result.Describe(tolerance);
        File.WriteAllText(Path.Combine(evidence, "diff.txt"), line + "\n");
        TestLog.Write("[MEASURE] FR-EDT-15 再起動の前後の画像の誤差: " + line);
        Assert.True(PngDiff.IsWithin(result, tolerance), $"再起動の前後の画像が許容値の外: {line}");
    }

    private static Vector3 Forward(Quaternion q)
    {
        // ランタイムの回転の行列の 3 行目と同じ式（ViewCameraSnapshot.Forward と同じ）。
        return new Vector3(
            2 * ((q.X * q.Z) + (q.Y * q.W)),
            2 * ((q.Y * q.Z) - (q.X * q.W)),
            1 - (2 * ((q.X * q.X) + (q.Y * q.Y))));
    }

    private static async Task WaitForAsync(Func<bool> condition, string message)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (DateTime.UtcNow < deadline)
        {
            if (condition())
            {
                return;
            }
            await Task.Delay(20);
        }
        throw new TimeoutException(message);
    }

    private static async Task WaitForViewReadyAsync(RuntimeQueryClient client, int count)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (DateTime.UtcNow < deadline)
        {
            if (client.Events<ViewReady>(ViewReady.MessageType).Count >= count)
            {
                return;
            }
            await Task.Delay(20);
        }
        throw new TimeoutException($"ViewReady が {count} 回届かなかった");
    }

    private static async Task<ViewCameraSnapshot> WaitForCameraAsync(RuntimeQueryClient client, Func<ViewCameraSnapshot, bool> predicate)
    {
        var deadline = DateTime.UtcNow + s_wait;
        ViewCameraSnapshot? last = null;
        while (DateTime.UtcNow < deadline)
        {
            var answer = await client.AskAsync<QueryViewCamera, QueryViewCameraResult>(QueryViewCamera.MessageType, new QueryViewCamera());
            if (ViewCameraState.ReadVector3(answer.Pivot) is { } pivot && ViewCameraState.ReadQuaternion(answer.Rotation) is { } rotation)
            {
                last = new ViewCameraSnapshot(pivot, rotation, answer.Distance, answer.Speed);
                if (predicate(last))
                {
                    return last;
                }
            }
            await Task.Delay(50);
        }
        throw new TimeoutException($"カメラが期待の値にならなかった。最後に読んだ値: {last}");
    }

    private static async Task CaptureAsync(RuntimeQueryClient client, string path)
    {
        var result = await client.AskAsync<CaptureFrame, CaptureFrameResult>(
            CaptureFrame.MessageType,
            new CaptureFrame { ViewId = SceneViewViewModel.SceneViewId, Path = path, EditorOverlay = false });
        Assert.True(result.Written, result.Error);
        Assert.True(File.Exists(path), string.Create(CultureInfo.InvariantCulture, $"{path} が書かれていない"));
    }
}

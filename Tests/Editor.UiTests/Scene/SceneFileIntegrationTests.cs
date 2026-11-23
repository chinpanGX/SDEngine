using System.Diagnostics;
using System.Globalization;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneFiles;

// FR-EDT-09 受け入れ条件 2、6（L2-i）。GPU で描く本物の Runtime.exe を起動する（D-TST-10）。
public sealed class SceneFileIntegrationTests : IDisposable
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);

    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-scene-it-" + System.Guid.NewGuid().ToString("N"));

    public SceneFileIntegrationTests()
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

    private static SchemaDocument LoadSchema()
    {
        return SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
    }

    private static (int ExitCode, string Output) RunRuntime(params string[] arguments)
    {
        var startInfo = new ProcessStartInfo(RuntimeExe.Path)
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            WorkingDirectory = Path.GetDirectoryName(RuntimeExe.Path)!,
        };
        foreach (var argument in arguments)
        {
            startInfo.ArgumentList.Add(argument);
        }
        using var process = Process.Start(startInfo) ?? throw new InvalidOperationException("Runtime.exe を起動できない");
        var output = new System.Text.StringBuilder();
        process.OutputDataReceived += (_, e) => { lock (output) { output.AppendLine(e.Data); } };
        process.ErrorDataReceived += (_, e) => { lock (output) { output.AppendLine(e.Data); } };
        process.BeginOutputReadLine();
        process.BeginErrorReadLine();
        if (!process.WaitForExit(s_wait + s_wait))
        {
            process.Kill(entireProcessTree: true);
            throw new TimeoutException($"Runtime.exe が終わらない: {string.Join(' ', arguments)}");
        }
        process.WaitForExit();
        return (process.ExitCode, output.ToString());
    }

    // 受け入れ条件 2: エディタが保存したシーンを、(a) 接続したランタイムに描かせて CaptureFrame{editorOverlay: false} で PNG に書き、
    // (b) 同じシーンのファイルをヘッドレスのランタイムが単体で読んで同じ解像度で描いたものと --compare で比べる（D-TST-04 の許容値。
    // tolerances.json: 平均絶対誤差 1/255 以下、最大誤差 8/255 以下）。
    [GpuDesktopFact]
    public async Task EditorSavedScene_DrawnByTheConnectedRuntime_MatchesTheSceneReadByTheRuntimeAlone()
    {
        var schema = LoadSchema();
        var serializer = new SceneSerializer(schema);

        // エディタ: テストシーンを開いて、保存する（保存したファイルが、単体の描画の入力になる）。
        var scene = new SceneDocument();
        serializer.Load(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "test_primitives.scene"), scene);
        var savedScene = Path.Combine(_folder, "saved.scene");
        serializer.Save(scene, savedScene);

        // 画像比較 CLI の置き場の形（<dir>/Images/<名前>.png と <dir>/tolerances.json。D-TST-04）。
        var images = Path.Combine(_folder, "Images");
        Directory.CreateDirectory(images);
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "tolerances.json"), Path.Combine(_folder, "tolerances.json"));
        var captured = Path.Combine(images, "captured.png");

        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path);
        using var session = new SyncSession(manager.Channel, scene, schema, null, TimeProvider.System);
        manager.AttachSync(session);
        var answer = new TaskCompletionSource<CaptureFrameResult>(TaskCreationOptions.RunContinuationsAsynchronously);
        const long corr = 91;
        session.MessageReceived += envelope =>
        {
            if (envelope.Type == CaptureFrameResult.MessageType && envelope.Corr == corr)
            {
                answer.TrySetResult(envelope.ReadBody<CaptureFrameResult>());
            }
        };

        manager.Start();
        // Connected は、全体送り（SyncApplied）のあと。これ以降のフレームに、シーンが入っている。
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        // 接続して描くビューは、シーンの Camera ではなく Scene View のカメラで描く（FR-SV-03）。単体の描画（シーンの Camera）と同じ絵を比べるため、
        // Scene View のカメラを、シーンの Main Camera（test_primitives.scene）の位置と向きに合わせる。
        var cameraSent = session.Send(Envelope.Create(EnvelopeKind.Command, SetViewCamera.MessageType, new SetViewCamera
        {
            ViewId = SceneViewViewModel.SceneViewId,
            Position = ViewCameraState.WriteVector3(new System.Numerics.Vector3(0f, 2.5f, -7f)),
            Rotation = ViewCameraState.WriteQuaternion(new System.Numerics.Quaternion(0.139173f, 0f, 0f, 0.990268f)),
            Distance = 10f,
        }));
        Assert.Equal(SendResult.Sent, cameraSent);
        var sent = session.Send(Envelope.Create(
            EnvelopeKind.Query, CaptureFrame.MessageType, new CaptureFrame { ViewId = SceneViewViewModel.SceneViewId, Path = captured, EditorOverlay = false }) with { Corr = corr });
        Assert.Equal(SendResult.Sent, sent);
        var finished = await Task.WhenAny(answer.Task, Task.Delay(s_wait));
        Assert.True(finished == answer.Task, "CaptureFrame の応答が届かない");
        var result = await answer.Task;
        Assert.True(result.Written, result.Error);
        Assert.True(File.Exists(captured));

        // 単体: 保存したシーンを、同じ解像度でヘッドレスに描き、接続して描いた絵と比べる。
        var (exitCode, output) = RunRuntime(
            "--scene", "test_primitives", "--scene-file", savedScene,
            "--resolution", string.Create(CultureInfo.InvariantCulture, $"{result.Width}x{result.Height}"),
            "--frames", "1", "--compare", captured);

        // 証拠: 2 枚の画像（接続して描いた絵と、単体で描いた絵）と比べた結果の行を、Build/scene-save/ に残す。
        var evidence = Path.Combine(BuildOutput.RepositoryRoot, "Build", "scene-save");
        Directory.CreateDirectory(evidence);
        File.Copy(captured, Path.Combine(evidence, "connected.png"), overwrite: true);
        RunRuntime(
            "--scene", "test_primitives", "--scene-file", savedScene,
            "--resolution", string.Create(CultureInfo.InvariantCulture, $"{result.Width}x{result.Height}"),
            "--frames", "1", "--capture", Path.Combine(evidence, "standalone.png"));
        var compareLines = output.Split('\n').Where(line => line.Contains("compare:", StringComparison.Ordinal));
        File.WriteAllText(Path.Combine(evidence, "compare.txt"), string.Join('\n', compareLines));

        Assert.True(exitCode == 0, $"--compare の終了コードが {exitCode}（0 以外は許容値の外か、描けていない）:\n{output}");
        Assert.Contains("result=PASS", output);
    }

    // 受け入れ条件 6: ランタイムは古い版を移行せず、エラーで終わる（0 以外の終了コードと、理由のログ）。
    [GpuDesktopFact]
    public void RuntimeReadingAnOldVersionScene_EndsWithAnError()
    {
        var text = File.ReadAllText(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "test_primitives.scene"));
        var old = text.Replace("Camera:\n  serializedVersion: 1", "Camera:\n  serializedVersion: 0", StringComparison.Ordinal);
        Assert.NotEqual(text, old);
        var path = Path.Combine(_folder, "old.scene");
        File.WriteAllText(path, old, new System.Text.UTF8Encoding(false));

        var (exitCode, output) = RunRuntime("--scene", "test_primitives", "--scene-file", path, "--frames", "1");

        Assert.NotEqual(0, exitCode);
        Assert.Contains("serializedVersion", output);
    }
}

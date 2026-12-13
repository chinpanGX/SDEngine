using System.Diagnostics;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using Xunit;

namespace SDEngine.Editor.UiTests.Connection;

// ランタイム停止時の継続と再起動（L2-i）。実際の Runtime.exe を --null-render で起動する。GPU もデスクトップも要らない。
// 待つ時間は暫定値（案）5 秒で進め、測った値を記録する（最後の人の確認で決める。実装で確定すること）。
public sealed class RuntimeStopIntegrationTests : IDisposable
{
    // 暫定値（案）。強制終了のあとに待つ長さ。
    private static readonly TimeSpan s_stoppedWait = TimeSpan.FromSeconds(5);
    private static readonly TimeSpan s_connectedWithin = TimeSpan.FromSeconds(30);

    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-stop-it-" + System.Guid.NewGuid().ToString("N"));

    public RuntimeStopIntegrationTests()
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

    private static void AddEntity(SceneDocument scene, SchemaDocument schema)
    {
        scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [
            ComponentData.CreateDefault(schema, "EntityInfo"),
            ComponentData.CreateDefault(schema, "Transform"),
        ]);
    }

    [Fact]
    public async Task KillingTheRuntime_KeepsEditorDataDigestAndSaveReload()
    {
        var schema = LoadSchema();
        var serializer = new SceneSerializer(schema);
        var scene = new SceneDocument();
        serializer.Load(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "test_primitives.scene"), scene);
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, "--null-render");
        using var session = new SyncSession(manager.Channel, scene, schema, null, TimeProvider.System);
        manager.AttachSync(session);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);
        // 読み込んだままではなく、保存していない編集がある状態で落とす（失われるとしたら、この編集）。
        var loaded = SceneDigest.Compute(scene, schema);
        AddEntity(scene, schema);
        var before = SceneDigest.Compute(scene, schema);
        Assert.NotEqual(loaded, before);

        var killed = Stopwatch.StartNew();
        manager.Process!.Kill();
        await manager.WaitForStateAsync(ConnectionState.Stopped, s_stoppedWait);
        TestLog.Record("強制終了から Stopped までの時間", killed.Elapsed);
        // 暫定値（案）の待ち（5 秒）が過ぎても、Stopped のまま・自動では再起動しない。
        await Task.Delay(s_stoppedWait);

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.True(manager.Process!.HasExited);
        Assert.NotNull(manager.ExitCode);
        // エディタのプロセス（このテストのプロセス）は生きていて、編集データは変わらない。
        Assert.Equal(before, SceneDigest.Compute(scene, schema));
        var saved = Path.Combine(_folder, "saved.scene");
        serializer.Save(scene, saved);
        var reloaded = new SceneDocument();
        serializer.Load(saved, reloaded);
        Assert.Equal(before, SceneDigest.Compute(reloaded, schema));

        // 止まっている間も、編集と保存ができる。
        AddEntity(scene, schema);
        var editedWhileStopped = SceneDigest.Compute(scene, schema);
        Assert.NotEqual(before, editedWhileStopped);
        serializer.Save(scene, saved);
        var reloadedAfterEdit = new SceneDocument();
        serializer.Load(saved, reloadedAfterEdit);
        Assert.Equal(editedWhileStopped, SceneDigest.Compute(reloadedAfterEdit, schema));

        // ボタン（RestartCommand）で、Connected に戻る。全体送りがやり直され、データは同じまま。
        var restarted = Stopwatch.StartNew();
        manager.RestartCommand.Execute(null);
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);
        TestLog.Record("再起動から Connected までの時間", restarted.Elapsed);
        Assert.Equal(editedWhileStopped, SceneDigest.Compute(scene, schema));
    }

    [Fact]
    public async Task KillingTheEditorProcess_EndsTheRuntime()
    {
        // エディタ役のプロセス（長く動くだけ）を、--editor-pid に渡す。これを強制終了すると、ランタイムが自分で終わる（孤児の対策）。
        using var editorRole = Process.Start(new ProcessStartInfo("ping.exe", "-n 300 127.0.0.1")
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
        }) ?? throw new InvalidOperationException("エディタ役のプロセスを起動できない");
        editorRole.BeginOutputReadLine();
        using var manager = RuntimeConnectionManager.Create(new RuntimeStartupOptions
        {
            RuntimeExePath = RuntimeExe.Path,
            RuntimeArguments = ["--null-render"],
            EditorPid = editorRole.Id,
        });
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);
        var runtime = manager.Process!;
        Assert.False(runtime.HasExited);

        var killed = Stopwatch.StartNew();
        editorRole.Kill();
        editorRole.WaitForExit();

        // 暫定値（案）の孤児の終了までの待ちは 2 秒。余裕をみて 15 秒まで待ち、測った値を記録する。
        Assert.True(runtime.WaitForExit(TimeSpan.FromSeconds(15)), "エディタのプロセスが無くなったのに、Runtime.exe が終わらない");
        TestLog.Record("エディタ消失から孤児のランタイムの終了までの時間", killed.Elapsed);
    }
}

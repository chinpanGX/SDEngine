using System.Diagnostics;
using System.IO;
using System.Text;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 作ったプロジェクトを、GPU で描く本物の Runtime.exe に読ませる。
public sealed class CreatedProjectRenderTests
{
    private static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(60);

    [GpuDesktopFact]
    public void CreatedProject_RendersWithoutDebugLayerMessages()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        using var folder = TempFolder.Create();
        var created = new ProjectCreator(schema).Create(folder.Path, "Game");
        Assert.True(created.Succeeded, created.Message);

        // ヘッドレスの実行は、メッシュの無いシーンを失敗にする。基本のシーンにはメッシュが無いので、1 つ足す。
        var serializer = new SceneSerializer(schema);
        var scene = new SceneDocument();
        serializer.Load(created.ScenePath!, scene);
        scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, EntityTemplates.Get("Cube").Build(schema));
        serializer.Save(scene, created.ScenePath!);

        var capture = Path.Combine(folder.Path, "created.png");
        var (exitCode, output) = RunRuntime(
            "--scene", created.ScenePath!, "--project-dir", created.Root!,
            "--frames", "1", "--capture", capture, "--debug-layer");

        Assert.True(exitCode == 0, output);
        Assert.Contains("Debug Layer: 有効", output, StringComparison.Ordinal);
        Assert.Contains("Debug Layer: エラー 0、警告 0", output, StringComparison.Ordinal);
        Assert.True(File.Exists(capture), output);
    }

    private static (int ExitCode, string Output) RunRuntime(params string[] arguments)
    {
        var startInfo = new ProcessStartInfo(RuntimeExe.Path)
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            // 日本語の行を調べるため。既定では端末の文字コードで読む。
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
            WorkingDirectory = Path.GetDirectoryName(RuntimeExe.Path)!,
        };
        foreach (var argument in arguments)
        {
            startInfo.ArgumentList.Add(argument);
        }
        using var process = Process.Start(startInfo) ?? throw new InvalidOperationException("Runtime.exe を起動できない");
        var output = new StringBuilder();
        process.OutputDataReceived += (_, e) => { lock (output) { output.AppendLine(e.Data); } };
        process.ErrorDataReceived += (_, e) => { lock (output) { output.AppendLine(e.Data); } };
        process.BeginOutputReadLine();
        process.BeginErrorReadLine();
        if (!process.WaitForExit(s_timeout))
        {
            process.Kill(entireProcessTree: true);
            throw new TimeoutException($"Runtime.exe が終わらない: {string.Join(' ', arguments)}");
        }
        process.WaitForExit();
        return (process.ExitCode, output.ToString());
    }
}

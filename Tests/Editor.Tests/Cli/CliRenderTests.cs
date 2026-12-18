using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

/// <summary><c>render</c>: Runtime.exe に渡す引数の並びと、失敗の扱い。Runtime.exe は起こさず、起こすところを差し替える。</summary>
[Collection(RenderLauncherCollection.Name)]
public sealed class CliRenderTests : IDisposable
{
    private readonly CliTestHost _host = new();
    private readonly IRuntimeLauncher _launcher = RenderVerbs.Launcher;
    private readonly string _runtimeDirectory = RenderVerbs.RuntimeDirectory;
    private readonly string _scene;

    public CliRenderTests()
    {
        Directory.CreateDirectory(_host.PathOf("Assets/Scenes"));
        _scene = Path.GetFullPath(_host.PathOf("Assets/Scenes/main.scene"));
        File.WriteAllText(_scene, "");
        // Runtime.exe のあるフォルダの代わり（中身は見ない。あることだけを確かめる）。
        RenderVerbs.RuntimeDirectory = _host.Root;
        File.WriteAllText(_host.PathOf("Runtime.exe"), "");
    }

    public void Dispose()
    {
        RenderVerbs.Launcher = _launcher;
        RenderVerbs.RuntimeDirectory = _runtimeDirectory;
        _host.Dispose();
    }

    [Fact]
    public void PassesSceneProjectResolutionFramesCapture()
    {
        var png = Path.GetFullPath(_host.PathOf("out/shot.png"));
        var fake = new FakeLauncher { WritesPng = true };
        RenderVerbs.Launcher = fake;

        var result = _host.Run("render", "Assets/Scenes/main.scene", "--out", "out/shot.png", "--resolution", "320x180", "--frames", "3");

        Assert.Equal(0, result.ExitCode);
        Assert.Equal(_host.PathOf("Runtime.exe"), fake.Executable);
        Assert.Equal(
            ["--scene", _scene, "--project-dir", _host.Root, "--resolution", "320x180", "--frames", "3", "--capture", png],
            fake.Arguments!);
        var json = JsonNode.Parse(result.Output)!;
        Assert.Equal(png, (string?)json["path"]);
        Assert.Equal(320, (int)json["width"]!);
        Assert.Equal(180, (int)json["height"]!);
    }

    [Fact]
    public void DefaultsTo1280x720AndOneFrame()
    {
        var fake = new FakeLauncher { WritesPng = true };
        RenderVerbs.Launcher = fake;

        var result = _host.Run("render", _scene, "--out", "shot.png");

        Assert.Equal(0, result.ExitCode);
        Assert.Equal(
            ["--scene", _scene, "--project-dir", _host.Root, "--resolution", "1280x720", "--frames", "1", "--capture", _host.PathOf("shot.png")],
            fake.Arguments!);
        var json = JsonNode.Parse(result.Output)!;
        Assert.Equal(1280, (int)json["width"]!);
        Assert.Equal(720, (int)json["height"]!);
    }

    [Fact]
    public void RuntimeFailureOrMissingPngReturnsOne()
    {
        // 0 以外で終わった（PNG はできている）。
        RenderVerbs.Launcher = new FakeLauncher { WritesPng = true, Result = new RuntimeRunResult(3, "[ERROR] シーンのファイルを開けない") };
        var failed = _host.Run("render", _scene, "--out", "shot.png");
        Assert.Equal(1, failed.ExitCode);
        Assert.Equal("", failed.Output);
        Assert.Contains("3", failed.Error);
        Assert.Contains("[ERROR] シーンのファイルを開けない", failed.Error);

        // 0 で終わったが PNG が無い。前の実行の PNG が残っていても、できたことにしない。
        Assert.True(File.Exists(_host.PathOf("shot.png")));
        RenderVerbs.Launcher = new FakeLauncher { Result = new RuntimeRunResult(0, "最後の行") };
        var missing = _host.Run("render", _scene, "--out", "shot.png");
        Assert.Equal(1, missing.ExitCode);
        Assert.Contains("最後の行", missing.Error);

        // 終わらなかった（終了コードが無い）。
        RenderVerbs.Launcher = new FakeLauncher { WritesPng = true, Result = new RuntimeRunResult(null, "途中") };
        var timedOut = _host.Run("render", _scene, "--out", "shot.png");
        Assert.Equal(1, timedOut.ExitCode);
        Assert.Contains("途中", timedOut.Error);
    }

    [Fact]
    public void MissingRuntimeExeReturnsOne()
    {
        File.Delete(_host.PathOf("Runtime.exe"));
        var fake = new FakeLauncher { WritesPng = true };
        RenderVerbs.Launcher = fake;

        var result = _host.Run("render", _scene, "--out", "shot.png");

        Assert.Equal(1, result.ExitCode);
        Assert.Contains("Runtime.exe", result.Error);
        Assert.Null(fake.Arguments);
    }

    [Fact]
    public void MissingOutOrBadResolutionIsUsageError()
    {
        RenderVerbs.Launcher = new FakeLauncher { WritesPng = true };
        Assert.Equal(2, _host.Run("render", _scene).ExitCode);
        Assert.Equal(2, _host.Run("render", _scene, "--out", "shot.png", "--resolution", "320").ExitCode);
        Assert.Equal(2, _host.Run("render", _scene, "--out", "shot.png", "--frames", "0").ExitCode);
    }

    /// <summary>Runtime.exe の代わり。渡された引数を覚え、<c>--capture</c> の先に空のファイルを書く。</summary>
    private sealed class FakeLauncher : IRuntimeLauncher
    {
        public bool WritesPng { get; init; }

        public RuntimeRunResult Result { get; init; } = new(0, "");

        public string? Executable { get; private set; }

        public string[]? Arguments { get; private set; }

        public RuntimeRunResult Run(string executable, IReadOnlyList<string> arguments, string workingDirectory, TimeSpan timeout)
        {
            Executable = executable;
            Arguments = [.. arguments];
            if (WritesPng)
            {
                File.WriteAllText(arguments[arguments.Count - 1], "");
            }
            return Result;
        }
    }
}

using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

/// <summary><c>editor open</c>: プロセスの一覧と起動を偽物に替えて、起動するかどうかの判定を確かめる。</summary>
public sealed class EditorVerbsTests : IDisposable
{
    private readonly CliTestHost _host = new();
    private readonly IEditorProcesses _processes = EditorVerbs.Processes;
    private readonly string _editorDirectory = EditorVerbs.EditorDirectory;
    private readonly FakeProcesses _fake = new();
    private readonly string _editor;

    public EditorVerbsTests()
    {
        File.WriteAllText(_host.PathOf("SDEngine.slnx"), "");
        _editor = PlaceEditor(_host.Root);
        EditorVerbs.Processes = _fake;
    }

    public void Dispose()
    {
        EditorVerbs.EditorDirectory = _editorDirectory;
        EditorVerbs.Processes = _processes;
        _host.Dispose();
    }

    private static string PlaceEditor(string root)
    {
        var directory = Path.Combine(root, "Build", "bin", "Debug");
        Directory.CreateDirectory(directory);
        var editor = Path.Combine(directory, "Editor.exe");
        File.WriteAllText(editor, "");
        EditorVerbs.EditorDirectory = directory;
        return editor;
    }

    private static void AssertResult(CliResult result, bool started, int pid)
    {
        Assert.Equal(0, result.ExitCode);
        var json = JsonNode.Parse(result.Output)!;
        Assert.Equal(started, (bool)json["started"]!);
        Assert.Equal(pid, (int)json["pid"]!);
    }

    private void AssertFailed(CliResult result, params string[] messageParts)
    {
        Assert.Equal(1, result.ExitCode);
        Assert.Equal("", result.Output);
        Assert.All(messageParts, part => Assert.Contains(part, result.Error, StringComparison.OrdinalIgnoreCase));
        Assert.Empty(_fake.Started);
    }

    [Fact]
    public void StartsEditorWhenNotRunning()
    {
        AssertResult(_host.Run("editor", "open"), started: true, pid: 4321);
        Assert.Equal([_editor], _fake.Started);
    }

    [Fact]
    public void ReturnsRunningEditorOfSamePath()
    {
        _fake.Running.Add(new EditorProcess(11, _host.PathOf(@"other\Editor.exe")));
        _fake.Running.Add(new EditorProcess(22, _editor.ToUpperInvariant()));
        AssertResult(_host.Run("editor", "open"), started: false, pid: 22);
        Assert.Empty(_fake.Started);
    }

    [Fact]
    public void StartsEditorWhenOnlyOtherPathIsRunning()
    {
        _fake.Running.Add(new EditorProcess(11, _host.PathOf(@"other\Editor.exe")));
        AssertResult(_host.Run("editor", "open"), started: true, pid: 4321);
        Assert.Equal([_editor], _fake.Started);
    }

    [Fact]
    public void FailsWhenProjectDiffers()
    {
        // --project は _host.Root のまま、Editor.exe の側だけを別のプロジェクトにする。
        var engine = _host.PathOf("engine");
        PlaceEditor(engine);
        File.WriteAllText(Path.Combine(engine, "SDEngine.slnx"), "");
        // engine は Root の下なので、--project の側のパスは、engine のパスを除いた残りで確かめる。
        var result = _host.Run("editor", "open");
        AssertFailed(result, engine);
        Assert.Contains(_host.Root, result.Error.Replace(engine, "", StringComparison.OrdinalIgnoreCase), StringComparison.OrdinalIgnoreCase);
    }

    [Fact]
    public void FailsWhenProjectDiffersEvenIfEditorIsRunning()
    {
        var engine = _host.PathOf("engine");
        _fake.Running.Add(new EditorProcess(22, PlaceEditor(engine)));
        File.WriteAllText(Path.Combine(engine, "SDEngine.slnx"), "");
        AssertFailed(_host.Run("editor", "open"), engine);
    }

    [Fact]
    public void FailsWhenEditorIsMissing()
    {
        File.Delete(_editor);
        AssertFailed(_host.Run("editor", "open"), _editor);
    }

    [Fact]
    public void FailsWhenProjectIsNotFound()
    {
        File.Delete(_host.PathOf("SDEngine.slnx"));
        AssertFailed(_host.Run("editor", "open"), EditorVerbs.EditorDirectory);
    }

    [Fact]
    public void AcceptsProjectWithTrailingSeparatorAndOtherCase()
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        var project = _host.Root.ToUpperInvariant() + Path.DirectorySeparatorChar;
        var code = CliApp.Run(["editor", "open", "--project", project], output, error);
        AssertResult(new CliResult(code, output.ToString(), error.ToString()), started: true, pid: 4321);
    }

    private sealed class FakeProcesses : IEditorProcesses
    {
        public List<EditorProcess> Running { get; } = [];

        public List<string> Started { get; } = [];

        public IReadOnlyList<EditorProcess> List() => Running;

        public int Start(string executable)
        {
            Started.Add(executable);
            return 4321;
        }
    }
}

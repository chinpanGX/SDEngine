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

    // _host.Root はエンジンの根として使う。引数の無い Editor.exe が開くのは、その下のデモ。
    private readonly string _demo;

    public EditorVerbsTests()
    {
        File.WriteAllText(_host.PathOf("SDEngine.slnx"), "");
        _demo = _host.PathOf(@"Samples\Demo");
        Directory.CreateDirectory(Path.Combine(_demo, "Assets"));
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

    // _host.Run は --project にエンジンの根を足すので使わない。
    private static CliResult Open(string project)
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = CliApp.Run(["editor", "open", "--project", project], output, error);
        return new CliResult(code, output.ToString(), error.ToString());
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
        AssertResult(Open(_demo), started: true, pid: 4321);
        Assert.Equal([_editor], _fake.Started);
    }

    [Fact]
    public void ReturnsRunningEditorOfSamePath()
    {
        _fake.Running.Add(new EditorProcess(11, _host.PathOf(@"other\Editor.exe")));
        _fake.Running.Add(new EditorProcess(22, _editor.ToUpperInvariant()));
        AssertResult(Open(_demo), started: false, pid: 22);
        Assert.Empty(_fake.Started);
    }

    [Fact]
    public void StartsEditorWhenOnlyOtherPathIsRunning()
    {
        _fake.Running.Add(new EditorProcess(11, _host.PathOf(@"other\Editor.exe")));
        AssertResult(Open(_demo), started: true, pid: 4321);
        Assert.Equal([_editor], _fake.Started);
    }

    [Fact]
    public void FailsWhenProjectDiffers()
    {
        // --project はデモのまま、Editor.exe の側だけを別のプロジェクトにする。
        var engine = _host.PathOf("engine");
        PlaceEditor(engine);
        File.WriteAllText(Path.Combine(engine, "SDEngine.slnx"), "");
        // engine は Root の下なので、--project の側のパスは、engine のパスを除いた残りで確かめる。
        var result = Open(_demo);
        AssertFailed(result, engine);
        Assert.Contains(_demo, result.Error.Replace(engine, "", StringComparison.OrdinalIgnoreCase), StringComparison.OrdinalIgnoreCase);
    }

    [Fact]
    public void FailsWhenProjectDiffersEvenIfEditorIsRunning()
    {
        var engine = _host.PathOf("engine");
        _fake.Running.Add(new EditorProcess(22, PlaceEditor(engine)));
        File.WriteAllText(Path.Combine(engine, "SDEngine.slnx"), "");
        AssertFailed(Open(_demo), engine);
    }

    [Fact]
    public void FailsWhenEditorIsMissing()
    {
        File.Delete(_editor);
        AssertFailed(Open(_demo), _editor);
    }

    [Fact]
    public void FailsWhenProjectIsNotFound()
    {
        File.Delete(_host.PathOf("SDEngine.slnx"));
        AssertFailed(Open(_demo), EditorVerbs.EditorDirectory);
    }

    [Fact]
    public void AcceptsProjectWithTrailingSeparatorAndOtherCase()
    {
        AssertResult(Open(_demo.ToUpperInvariant() + Path.DirectorySeparatorChar), started: true, pid: 4321);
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

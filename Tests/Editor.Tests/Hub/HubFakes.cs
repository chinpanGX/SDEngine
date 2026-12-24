using System.ComponentModel;
using System.IO;
using SDEngine.Editor.Core.Hub;

namespace SDEngine.Editor.Tests.Hub;

/// <summary>受けた引数を呼び出しごとに記録し、プロセスは起動しない。</summary>
internal sealed class FakeEditorLauncher : IEditorLauncher
{
    public List<IReadOnlyList<string>> Calls { get; } = [];

    /// <summary>null でなければ、起動の代わりに投げる。</summary>
    public Win32Exception? Error { get; set; }

    public void Launch(IReadOnlyList<string> arguments)
    {
        if (Error is not null)
        {
            throw Error;
        }
        Calls.Add([.. arguments]);
    }
}

/// <summary>決めた値を返す。null は取り消し。</summary>
internal sealed class FakeFolderPicker : IFolderPicker
{
    public string? Folder { get; set; }

    public string? Pick() => Folder;
}

/// <summary>UTC の時刻をテストが決め、画面の時刻を +09:00 に固定する時計。</summary>
internal sealed class HubClock : TimeProvider
{
    public DateTimeOffset Now { get; set; } = new(2026, 12, 24, 1, 2, 0, TimeSpan.Zero);

    public override TimeZoneInfo LocalTimeZone { get; } =
        TimeZoneInfo.CreateCustomTimeZone("Test+9", TimeSpan.FromHours(9), "Test+9", "Test+9");

    public override DateTimeOffset GetUtcNow() => Now;
}

/// <summary>一時フォルダの中の、プロジェクトのフォルダと Projects.json、偽物を付けた HubViewModel。</summary>
internal sealed class HubFixture : IDisposable
{
    public static readonly string[] CommonArguments = ["--settings-dir", "C:\\s", "--no-activate"];

    public HubFixture()
    {
        Root = Path.Combine(Path.GetTempPath(), "SDEngine.HubTests", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Root);
    }

    public string Root { get; }

    public string ProjectsFile => Path.Combine(Root, "Projects.json");

    public string SchemaPath { get; set; } = Path.Combine(RepoFile.Root, "Editor", "Editor.Core", "Protocol", "schema.json");

    public FakeEditorLauncher Launcher { get; } = new();

    public FakeFolderPicker Picker { get; } = new();

    public HubClock Clock { get; } = new();

    public string PathOf(string name) => Path.Combine(Root, name);

    /// <summary><c>Assets/</c> のあるフォルダを作る。</summary>
    public string AddProject(string name)
    {
        Directory.CreateDirectory(Path.Combine(PathOf(name), "Assets"));
        return PathOf(name);
    }

    /// <summary>Projects.json に書く。並びは、渡した順。</summary>
    public void WriteList(params (string Path, DateTimeOffset LastOpened)[] entries)
    {
        var list = ProjectList.Load(ProjectsFile);
        foreach (var (path, lastOpened) in entries.Reverse())
        {
            list.MoveToTop(path, lastOpened);
        }
        list.Save();
    }

    public HubViewModel CreateHub()
    {
        return new HubViewModel(new HubOptions(ProjectsFile, CommonArguments, true), SchemaPath, Launcher, Picker, Clock);
    }

    public void Dispose() => Directory.Delete(Root, recursive: true);
}

using System.ComponentModel;
using System.Diagnostics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Settings;

namespace SDEngine.Editor.Cli;

/// <summary>動いている Editor.exe。</summary>
public readonly record struct EditorProcess(int Id, string Executable);

/// <summary>Editor.exe のプロセスの一覧と起動。テストが差し替える。</summary>
public interface IEditorProcesses
{
    /// <summary>名前が Editor のプロセスのうち、実行ファイルのパスを読めるもの。パスは絞らない。</summary>
    IReadOnlyList<EditorProcess> List();

    /// <summary>起動し、終わりを待たずにプロセス ID を返す。起動できなければ <see cref="CliException"/>。</summary>
    int Start(string executable);
}

/// <summary>エディタの起動（<c>editor open</c>）。動いているエディタには命令を送らない。</summary>
public static class EditorVerbs
{
    /// <summary>プロセスの一覧と起動。テストが偽物に差し替える。</summary>
    public static IEditorProcesses Processes { get; set; } = new SystemProcesses();

    /// <summary>Editor.exe のあるフォルダ。既定は Editor.Cli.exe と同じフォルダ。</summary>
    public static string EditorDirectory { get; set; } = AppContext.BaseDirectory;

    /// <summary>
    /// <c>editor open</c>: Editor.exe を起動し、終わりを待たずに <c>{"started","pid"}</c> を返す。
    /// 同じパスの Editor.exe が動いていれば起動せず、<c>started</c> を偽にしてそのプロセスの ID を返す。
    /// Editor.exe が無いとき、Editor.exe の開くプロジェクトが決まらないとき、<c>--project</c> と違うときは失敗する。
    /// </summary>
    public static JsonNode Open(CliContext context, CliArguments arguments)
    {
        var editor = Path.Combine(EditorDirectory, "Editor.exe");
        if (!File.Exists(editor))
        {
            throw new CliException($"Editor.exe が無い: {editor}");
        }
        var repository = FindRepositoryRoot(EditorDirectory)
            ?? throw new CliException($"Editor.exe の開くプロジェクト（SDEngine.slnx）が見つからない: {EditorDirectory} から上");
        // 引数の無い Editor.exe が開くのは、エンジンの根ではなくデモのプロジェクト。
        var editorProject = Path.GetFullPath(Path.Combine(repository, EditorProject.DemoProjectFolder));
        // 動いているエディタがあっても先に断る。別のプロジェクトを指定した呼び出し側に、目的のプロジェクトが開いているように見せないため。
        if (!IsSamePath(editorProject, context.ProjectRoot))
        {
            throw new CliException($"Editor.exe の開くプロジェクトが --project と違う: {editorProject} と {context.ProjectRoot}");
        }
        foreach (var process in Processes.List())
        {
            if (IsSamePath(process.Executable, editor))
            {
                return new JsonObject { ["started"] = false, ["pid"] = process.Id };
            }
        }
        return new JsonObject { ["started"] = true, ["pid"] = Processes.Start(editor) };
    }

    private static bool IsSamePath(string a, string b) =>
        string.Equals(Normalize(a), Normalize(b), StringComparison.OrdinalIgnoreCase);

    private static string Normalize(string path) => Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));

    // Editor.exe が起動したときと同じ探し方にする。違うと、開くプロジェクトを誤って判定する。
    private static string? FindRepositoryRoot(string start)
    {
        for (var directory = new DirectoryInfo(start); directory is not null; directory = directory.Parent)
        {
            if (File.Exists(Path.Combine(directory.FullName, "SDEngine.slnx")))
            {
                return directory.FullName;
            }
        }
        return null;
    }

    private sealed class SystemProcesses : IEditorProcesses
    {
        public IReadOnlyList<EditorProcess> List()
        {
            var found = new List<EditorProcess>();
            foreach (var process in Process.GetProcessesByName("Editor"))
            {
                using (process)
                {
                    try
                    {
                        if (process.MainModule?.FileName is { } executable)
                        {
                            found.Add(new EditorProcess(process.Id, executable));
                        }
                    }
                    catch (Exception e) when (e is Win32Exception or InvalidOperationException)
                    {
                        // 権限の高いプロセスと、途中で終わったプロセスは、パスを読めない。関係のない Editor でも起きるので飛ばす。
                    }
                }
            }
            return found;
        }

        public int Start(string executable)
        {
            var start = new ProcessStartInfo(executable)
            {
                // false にすると呼び出し側のパイプが Editor.exe に渡り、エディタを閉じるまで呼び出し側が読み終われない。
                UseShellExecute = true,
                WorkingDirectory = Path.GetDirectoryName(executable)!,
            };
            try
            {
                using var process = Process.Start(start) ?? throw new CliException($"Editor.exe を起動できない: {executable}");
                return process.Id;
            }
            catch (Win32Exception e)
            {
                throw new CliException($"Editor.exe を起動できない: {executable} {e.Message}");
            }
        }
    }
}

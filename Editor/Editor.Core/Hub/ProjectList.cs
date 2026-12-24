using System.Text.Json;

namespace SDEngine.Editor.Core.Hub;

/// <summary>一覧の 1 件。</summary>
/// <param name="Path">プロジェクトの根。<see cref="ProjectList.Normalize"/> したあとの絶対パス。</param>
/// <param name="LastOpened">最後に開いた日時（UTC）。</param>
public sealed record ProjectEntry(string Path, DateTimeOffset LastOpened);

/// <summary>
/// Hub のプロジェクトの一覧と、その保存先の Projects.json。
/// ほかの Hub.exe が足した項目を消さないように、変えるたびに <see cref="Load"/> で読み直してから使う。
/// </summary>
public sealed class ProjectList
{
    private static readonly JsonSerializerOptions s_json = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        WriteIndented = true,
    };

    private readonly string _file;
    private readonly List<ProjectEntry> _entries;
    private readonly bool _canSave;

    private ProjectList(string file, List<ProjectEntry> entries, string? warning = null, bool canSave = true)
    {
        _file = file;
        _entries = entries;
        Warning = warning;
        _canSave = canSave;
    }

    /// <summary>一覧を読めなかった理由。読めたときと、ファイルがまだ無いときは null。</summary>
    public string? Warning { get; }

    /// <summary>新しい順。</summary>
    public IReadOnlyList<ProjectEntry> Entries => _entries;

    /// <summary>
    /// ファイルから読む。例外は投げず、読めない理由を <see cref="Warning"/> に入れて、空の一覧を返す。
    /// 中身が壊れたファイルは、名前を変えて残す。
    /// </summary>
    public static ProjectList Load(string file)
    {
        try
        {
            if (Parse(File.ReadAllText(file)) is { } entries)
            {
                return new ProjectList(file, entries);
            }
            var backup = UnusedBackupPath(file);
            File.Move(file, backup);
            return new ProjectList(file, [], $"プロジェクトの一覧が壊れていたので、空の一覧で始めます。元のファイルは {backup} です");
        }
        catch (Exception exception) when (exception is FileNotFoundException or DirectoryNotFoundException)
        {
            return new ProjectList(file, []);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            // 中身は正しいかもしれないので、空の一覧で上書きしない。
            return new ProjectList(file, [], $"プロジェクトの一覧を読めないので、今回は一覧を保存しません: {exception.Message}", canSave: false);
        }
    }

    /// <summary>絶対パスにして、末尾の区切りを外す。</summary>
    public static string Normalize(string path) => Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));

    /// <summary>先頭に入れる。同じフォルダの項目があれば、置き換える。</summary>
    public void MoveToTop(string root, DateTimeOffset openedAt)
    {
        Remove(root);
        _entries.Insert(0, new ProjectEntry(Normalize(root), openedAt.ToUniversalTime()));
    }

    /// <summary>一覧から外す。無ければ何もしない。フォルダには触らない。</summary>
    public void Remove(string root)
    {
        var path = Normalize(root);
        _entries.RemoveAll(entry => string.Equals(entry.Path, path, StringComparison.OrdinalIgnoreCase));
    }

    /// <summary>
    /// ファイルに書く。途中で失敗しても元のファイルが壊れないように、一時ファイルに書いてから置き換える。
    /// <see cref="Load"/> がファイルを読めなかったときは、何もしない。
    /// </summary>
    /// <exception cref="IOException">書けない。</exception>
    /// <exception cref="UnauthorizedAccessException">書けない。</exception>
    public void Save()
    {
        if (!_canSave)
        {
            return;
        }
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(_file))!);
        var temporary = _file + ".tmp";
        try
        {
            var content = new FileContent([.. _entries.Select(entry => new FileEntry(entry.Path, entry.LastOpened))]);
            File.WriteAllText(temporary, JsonSerializer.Serialize(content, s_json));
            File.Move(temporary, _file, overwrite: true);
        }
        finally
        {
            if (File.Exists(temporary))
            {
                File.Delete(temporary);
            }
        }
    }

    /// <returns>壊れているときは null。</returns>
    private static List<ProjectEntry>? Parse(string text)
    {
        try
        {
            if (JsonSerializer.Deserialize<FileContent>(text, s_json)?.Projects is not { } projects)
            {
                return null;
            }
            var entries = new List<ProjectEntry>();
            foreach (var project in projects)
            {
                if (project is not { Path: { } path, LastOpened: { } lastOpened } || !Path.IsPathFullyQualified(path))
                {
                    return null;
                }
                entries.Add(new ProjectEntry(Normalize(path), lastOpened.ToUniversalTime()));
            }
            return entries;
        }
        catch (Exception exception) when (exception is JsonException or ArgumentException or PathTooLongException)
        {
            // 後ろの 2 つは、パスとして使えない文字列。
            return null;
        }
    }

    // 前に残したファイルを消さないように、空いている番号を使う。
    private static string UnusedBackupPath(string file)
    {
        var path = file + ".bak";
        for (var number = 2; Path.Exists(path); ++number)
        {
            path = $"{file}.bak{number}";
        }
        return path;
    }

    private sealed record FileContent(List<FileEntry?>? Projects);

    private sealed record FileEntry(string? Path, DateTimeOffset? LastOpened);
}

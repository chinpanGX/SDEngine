using System.Text;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Logging;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>
/// テストごとの使い捨てのプロジェクトの根（一時フォルダ。終わったら消す）。<c>Assets/</c> にファイルを置き、
/// <see cref="AssetDatabase"/> と警告の出し先（<see cref="LogStore"/>）を持つ（FR-PRJ-05）。
/// </summary>
internal sealed class AssetProject : IDisposable
{
    public AssetProject()
    {
        Root = Path.Combine(Path.GetTempPath(), "sdengine-assets-" + System.Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(Root, "Assets"));
        Logs = new LogStore();
        Database = new AssetDatabase(Root, Logs);
    }

    public string Root { get; }

    public LogStore Logs { get; }

    public AssetDatabase Database { get; }

    public IEnumerable<LogEntry> Warnings => Logs.Entries.Where(entry => entry.Level == LogLevel.Warning);

    public string Full(string relative) => Path.Combine(Root, relative.Replace('/', Path.DirectorySeparatorChar));

    /// <summary>ファイルを置く（上のフォルダも作る）。内容は何でもよい。</summary>
    public void Write(string relative, string content = "x")
    {
        var full = Full(relative);
        Directory.CreateDirectory(Path.GetDirectoryName(full)!);
        File.WriteAllText(full, content, new UTF8Encoding(false));
    }

    public void MakeFolder(string relative)
    {
        Directory.CreateDirectory(Full(relative));
    }

    public bool Exists(string relative) => File.Exists(Full(relative)) || Directory.Exists(Full(relative));

    public string Read(string relative) => File.ReadAllText(Full(relative));

    /// <summary>外部のエクスプローラーなどで、ファイルだけを動かす（<c>.meta</c> は置き去り）。</summary>
    public void ExternalMoveFileOnly(string from, string to)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Full(to))!);
        File.Move(Full(from), Full(to));
    }

    /// <summary>外部で、ファイルと <c>.meta</c> を一緒に動かす。</summary>
    public void ExternalMoveWithMeta(string from, string to)
    {
        ExternalMoveFileOnly(from, to);
        File.Move(Full(from + ".meta"), Full(to + ".meta"));
    }

    public AssetGuid Guid(string path)
    {
        Assert.True(Database.TryGetGuid(path, out var guid), $"表に無い: {path}");
        return guid;
    }

    public void Dispose()
    {
        try
        {
            Directory.Delete(Root, recursive: true);
        }
        catch (IOException)
        {
        }
        catch (UnauthorizedAccessException)
        {
        }
    }
}

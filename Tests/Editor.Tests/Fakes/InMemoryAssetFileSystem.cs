using SDEngine.Editor.Core.Project;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>
/// メモリ上のアセットの置き場（<see cref="IAssetFileSystem"/> の偽物）。パスは「/」区切りの相対パス。
/// 末尾が「/」のものはフォルダ。上のフォルダは、なくても作る。<c>.meta</c> は、本物と同じく列挙の結果から外す。
/// </summary>
public sealed class InMemoryAssetFileSystem : IAssetFileSystem
{
    private readonly HashSet<string> _folders = new(StringComparer.Ordinal);
    private readonly HashSet<string> _files = new(StringComparer.Ordinal);

    public InMemoryAssetFileSystem(params string[] paths)
    {
        foreach (var path in paths)
        {
            var isFolder = path.EndsWith('/');
            var trimmed = path.TrimEnd('/');
            if (isFolder)
            {
                _folders.Add(trimmed);
            }
            else
            {
                _files.Add(trimmed);
            }
            for (var index = trimmed.LastIndexOf('/'); index > 0; index = trimmed.LastIndexOf('/', index - 1))
            {
                _folders.Add(trimmed[..index]);
            }
        }
    }

    public bool FolderExists(string folder) => _folders.Contains(folder);

    public IReadOnlyList<string> GetSubfolders(string folder) =>
        _folders.Where(path => ParentOf(path) == folder).Order(StringComparer.OrdinalIgnoreCase).ToList();

    public IReadOnlyList<string> GetFiles(string folder) =>
        _files.Where(path => ParentOf(path) == folder && !path.EndsWith(".meta", StringComparison.OrdinalIgnoreCase))
              .Order(StringComparer.OrdinalIgnoreCase).ToList();

    private static string ParentOf(string path)
    {
        var index = path.LastIndexOf('/');
        return index < 0 ? "" : path[..index];
    }
}

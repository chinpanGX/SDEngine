namespace SDEngine.Editor.Core.Project;

/// <summary>
/// ディスク上の <see cref="IAssetFileSystem"/>（FR-PRJ-01）。<c>root</c>（リポジトリの直下）からの相対パスを「/」区切りで受け渡す。
/// 読めないフォルダ（権限、途中で消えた）は、無いものとして空を返す。
/// </summary>
public sealed class PhysicalAssetFileSystem : IAssetFileSystem
{
    private const string MetaExtension = ".meta";

    private readonly string _root;

    public PhysicalAssetFileSystem(string root)
    {
        _root = Path.GetFullPath(root);
    }

    public bool FolderExists(string folder) => Directory.Exists(ToFullPath(folder));

    public IReadOnlyList<string> GetSubfolders(string folder) =>
        List(folder, Directory.EnumerateDirectories, includeMeta: true);

    public IReadOnlyList<string> GetFiles(string folder) =>
        List(folder, Directory.EnumerateFiles, includeMeta: false);

    private string ToFullPath(string relativePath) => Path.Combine(_root, relativePath.Replace('/', Path.DirectorySeparatorChar));

    private List<string> List(string folder, Func<string, IEnumerable<string>> enumerate, bool includeMeta)
    {
        try
        {
            return enumerate(ToFullPath(folder))
                .Select(full => Path.GetRelativePath(_root, full).Replace(Path.DirectorySeparatorChar, '/'))
                .Where(path => includeMeta || !path.EndsWith(MetaExtension, StringComparison.OrdinalIgnoreCase))
                .Order(StringComparer.OrdinalIgnoreCase)
                .ToList();
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            return [];
        }
    }
}

using System.IO;

namespace SDEngine.Editor.Tests;

/// <summary>
/// リポジトリのファイルを、リポジトリの直下からの相対パスで読む。
/// テストの dll から上へ向かって SDEngine.slnx を探す。
/// </summary>
internal static class RepoFile
{
    public static string Root { get; } = FindRoot();

    public static string Read(string relativePath)
    {
        return File.ReadAllText(Path.Combine(Root, relativePath));
    }

    /// <summary>共有のテスト用データ（Tests/Data/Protocol/）を読む。</summary>
    public static string ReadTestData(string fileName)
    {
        return Read(Path.Combine("Tests", "Data", "Protocol", fileName));
    }

    private static string FindRoot()
    {
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory != null; directory = directory.Parent)
        {
            if (File.Exists(Path.Combine(directory.FullName, "SDEngine.slnx")))
            {
                return directory.FullName;
            }
        }
        throw new InvalidOperationException("リポジトリの直下（SDEngine.slnx）が見つからない");
    }
}

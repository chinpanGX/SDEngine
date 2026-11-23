namespace SDEngine.Editor.Core.Project;

/// <summary>
/// アセットのフォルダとファイルを列挙する窓口（FR-PRJ-01）。パスは、リポジトリの直下からの「/」区切りの相対パス（例: <c>Assets/Profiles</c>）。
/// <c>.meta</c> は結果から外す（一覧に出さない。<c>.meta</c> の扱いは FR-PRJ-05）。テストではメモリ上の偽物に替える。
/// </summary>
public interface IAssetFileSystem
{
    /// <summary>フォルダがあるか。</summary>
    bool FolderExists(string folder);

    /// <summary>直下の子フォルダの相対パス。名前の順（大文字小文字を区別しない）。フォルダが無ければ空。</summary>
    IReadOnlyList<string> GetSubfolders(string folder);

    /// <summary>直下のファイルの相対パス（<c>.meta</c> を除く）。名前の順（大文字小文字を区別しない）。フォルダが無ければ空。</summary>
    IReadOnlyList<string> GetFiles(string folder);
}

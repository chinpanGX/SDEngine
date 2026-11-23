namespace SDEngine.Editor.Core.Assets;

/// <summary>ファイルの変更の種類。名前の変更は、<see cref="Deleted"/>（古い名前）と <see cref="Created"/>（新しい名前）の 2 つで表す。</summary>
public enum FileChangeKind
{
    Created,
    Changed,
    Deleted,
}

/// <summary>ファイル監視が受けた変更 1 件。</summary>
/// <param name="FullPath">絶対パス。</param>
/// <param name="Kind">変更の種類。</param>
public readonly record struct FileChange(string FullPath, FileChangeKind Kind);

/// <summary><see cref="AssetWatcher"/> が受け手に渡す、外部の変更 1 件。</summary>
/// <param name="Path">プロジェクトの根からの「/」区切りの相対パス（例: <c>Assets/Profiles/Sky.volumeprofile</c>）。</param>
/// <param name="Kind">変更の種類。</param>
public readonly record struct AssetFileChange(string Path, FileChangeKind Kind);

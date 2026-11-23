using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Create が作ったアセット。</summary>
/// <param name="Path">プロジェクトの根からの「/」区切りのパス。</param>
/// <param name="Guid">GUID（<c>.meta</c> の）。</param>
public readonly record struct CreatedAsset(string Path, AssetGuid Guid);

/// <summary>
/// Project の Create（FR-PRJ-04）。種類ごとの初期の中身と <c>.meta</c> を、エディタが直接ディスクに書く（ランタイムが止まっていても作れる）。
/// 中身は既存の書き手（SceneSerializer、VolumeProfileDocument、MaterialDocument）で書く。Undo の対象にしない（NFR-05）。
/// 書いたファイルは <see cref="FileWritten"/> で知らせるので、ファイル監視が二重に取り込まない（FR-PRJ-03）。UI スレッドだけで使う。
/// </summary>
public sealed class AssetFactory(AssetDatabase database, SchemaDocument schema)
{
    private readonly SceneSerializer _scenes = new(schema);

    /// <summary>ファイルを書いたとき（絶対パス。内容のファイルと <c>.meta</c> の両方）。</summary>
    public event Action<string>? FileWritten;

    /// <param name="kind">種類。</param>
    /// <param name="folder">作るフォルダ（プロジェクトの根からの相対パス）。無ければ作る。</param>
    /// <param name="name">拡張子を除いた名前。null なら種類ごとの初期の名前（同名があれば番号を足す）。</param>
    /// <exception cref="IOException">書けない。</exception>
    public CreatedAsset Create(AssetKind kind, string folder, string? name = null)
    {
        var (defaultName, extension) = NewAssetTemplates.NameOf(kind);
        var folderPath = AssetDatabase.Normalize(folder).TrimEnd('/');
        var directory = database.FullPath(folderPath);
        var unique = AssetNaming.MakeUnique(directory, name ?? defaultName, extension);
        var path = folderPath + "/" + unique + extension;
        var full = database.FullPath(path);
        Directory.CreateDirectory(directory);
        switch (kind)
        {
            case AssetKind.Scene:
                _scenes.Save(NewAssetTemplates.Scene(schema), full);
                break;
            case AssetKind.VolumeProfile:
                NewAssetTemplates.VolumeProfile(schema, full).Save();
                break;
            case AssetKind.Material:
                NewAssetTemplates.Material(unique, full).Save();
                break;
            default:
                throw new ArgumentOutOfRangeException(nameof(kind), kind, null);
        }
        FileWritten?.Invoke(full);
        database.Track(path);   // .meta を書く（AssetDatabase.FileWritten が控えに足す）
        if (!database.TryGetGuid(path, out var guid))
        {
            throw new IOException($"{path} を GUID の表に載せられなかった");
        }
        return new CreatedAsset(path, guid);
    }
}

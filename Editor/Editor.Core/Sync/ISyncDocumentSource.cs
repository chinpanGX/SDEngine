using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// 全体送りで運ぶドキュメント（VolumeProfile、Material）の置き場。シーンが GUID で参照するドキュメントの、
/// ファイルと同じ YAML の文字列と digest を返す。<see cref="IDocumentDigestSource.HasKind"/> が偽の種類は、運ばない。
/// </summary>
public interface ISyncDocumentSource : IDocumentDigestSource
{
    /// <summary>持っていないときは null。</summary>
    string? GetYaml(string kind, string guid);
}

/// <summary>Volume の Profile を <see cref="VolumeProfileStore"/> から引く <see cref="ISyncDocumentSource"/>。</summary>
public sealed class VolumeProfileSyncSource(VolumeProfileStore store) : ISyncDocumentSource
{
    public bool HasKind(string kind)
    {
        return kind == VolumeProfileDigest.Kind;
    }

    public ulong? GetDigest(string kind, string guid)
    {
        return Find(kind, guid) is { } document ? VolumeProfileDigest.Compute(document, store.Schema) : null;
    }

    public string? GetYaml(string kind, string guid)
    {
        return Find(kind, guid) is { } document ? VolumeProfileSerializer.Write(document) : null;
    }

    private VolumeProfileDocument? Find(string kind, string guid)
    {
        return kind == VolumeProfileDigest.Kind && store.ResolvePath(guid) is { } path ? store.Find(path) : null;
    }
}

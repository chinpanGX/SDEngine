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

    /// <summary>シーンが参照しないが、全体送りで一緒に運ぶドキュメント（Render Pipeline Asset など）。</summary>
    IReadOnlyList<(string Kind, string Guid)> ExtraDocuments => [];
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

/// <summary>
/// Render Pipeline Asset（FR-INS-09）を、種類 <c>RenderPipelineAsset</c> のドキュメントとして運ぶ <see cref="ISyncDocumentSource"/>。
/// シーンが参照するものではないので digest には入らない（<see cref="HasKind"/> は偽）。全体送りのときに、<see cref="ExtraDocuments"/> として 1 つ送る。
/// </summary>
public sealed class RenderPipelineAssetSyncSource(RenderPipelineAssetDocument? document) : ISyncDocumentSource
{
    public const string Kind = "RenderPipelineAsset";

    public bool HasKind(string kind)
    {
        return false;
    }

    public ulong? GetDigest(string kind, string guid)
    {
        return null;
    }

    public string? GetYaml(string kind, string guid)
    {
        return kind == Kind && Guid() == guid && document is not null ? RenderPipelineAssetSerializer.Write(document) : null;
    }

    public IReadOnlyList<(string Kind, string Guid)> ExtraDocuments => Guid() is { } guid ? [(Kind, guid)] : [];

    private string? Guid()
    {
        return GuidOf(document);
    }

    /// <summary>ファイルの <c>.meta</c> の GUID。.meta が無い、読めないときは null。</summary>
    public static string? GuidOf(RenderPipelineAssetDocument? document)
    {
        if (document?.Path is not { } path || !File.Exists(path + ".meta"))
        {
            return null;
        }
        try
        {
            foreach (var line in File.ReadLines(path + ".meta"))
            {
                if (line.StartsWith("guid:", StringComparison.Ordinal))
                {
                    return line["guid:".Length..].Trim();
                }
            }
        }
        catch (IOException)
        {
        }
        return null;
    }
}

/// <summary>2 つの <see cref="ISyncDocumentSource"/> を重ねる。種類を持つ方に引く。</summary>
public sealed class CompositeSyncSource(ISyncDocumentSource first, ISyncDocumentSource second) : ISyncDocumentSource
{
    public bool HasKind(string kind)
    {
        return first.HasKind(kind) || second.HasKind(kind);
    }

    public ulong? GetDigest(string kind, string guid)
    {
        return first.GetDigest(kind, guid) ?? second.GetDigest(kind, guid);
    }

    public string? GetYaml(string kind, string guid)
    {
        return first.GetYaml(kind, guid) ?? second.GetYaml(kind, guid);
    }

    public IReadOnlyList<(string Kind, string Guid)> ExtraDocuments => [.. first.ExtraDocuments, .. second.ExtraDocuments];
}

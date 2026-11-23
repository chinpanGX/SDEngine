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

    /// <summary>
    /// シーンの参照には出ないが、全体送りで運ぶドキュメント（開いていて編集中の Material。FR-INS-08）。
    /// digest には入れない。既定は無し。
    /// </summary>
    IEnumerable<(string Kind, string Guid)> GetExtraDocuments() => [];
}

/// <summary>複数の <see cref="ISyncDocumentSource"/> を 1 つに束ねる。種類ごとに、持っている最初のものが答える。</summary>
public sealed class CompositeSyncDocumentSource(params ISyncDocumentSource[] sources) : ISyncDocumentSource
{
    public bool HasKind(string kind)
    {
        return sources.Any(source => source.HasKind(kind));
    }

    public ulong? GetDigest(string kind, string guid)
    {
        return sources.Select(source => source.GetDigest(kind, guid)).FirstOrDefault(digest => digest is not null);
    }

    public string? GetYaml(string kind, string guid)
    {
        return sources.Select(source => source.GetYaml(kind, guid)).FirstOrDefault(yaml => yaml is not null);
    }

    public IEnumerable<(string Kind, string Guid)> GetExtraDocuments()
    {
        return sources.SelectMany(source => source.GetExtraDocuments());
    }
}

/// <summary>
/// 開いている Material のうち、未保存の編集があるものを全体送りで運ぶ <see cref="ISyncDocumentSource"/>（FR-INS-08）。
/// シーンの digest には入れない（<see cref="IDocumentDigestSource.HasKind"/> は偽）。
/// </summary>
public sealed class MaterialSyncSource(MaterialStore store) : ISyncDocumentSource
{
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
        return kind == MaterialSyncBridge.MaterialKind && Find(guid) is { } document ? MaterialSerializer.Write(document) : null;
    }

    public IEnumerable<(string Kind, string Guid)> GetExtraDocuments()
    {
        return store.OpenDocuments.Where(document => document.IsDirty && document.Guid is not null)
            .Select(document => (MaterialSyncBridge.MaterialKind, document.Guid!));
    }

    private MaterialDocument? Find(string guid)
    {
        return store.OpenDocuments.FirstOrDefault(document => string.Equals(document.Guid, guid, StringComparison.OrdinalIgnoreCase));
    }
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
/// シーンが参照するものではないので digest には入らない（<see cref="HasKind"/> は偽）。全体送りのときに、<see cref="ISyncDocumentSource.GetExtraDocuments"/> として 1 つ送る。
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

    public IEnumerable<(string Kind, string Guid)> GetExtraDocuments()
    {
        return Guid() is { } guid ? [(Kind, guid)] : [];
    }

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

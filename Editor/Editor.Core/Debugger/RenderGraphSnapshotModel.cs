using System.Text.Json.Nodes;

namespace SDEngine.Editor.Core.Debugger;

/// <summary>パスの読み書きの種類（R / W / RW。なしは、そのパスがそのリソースを使わない）。</summary>
public enum RenderGraphAccess
{
    None,
    Read,
    Write,
    ReadWrite,
}

/// <summary>パス 1 つ。<see cref="Order"/> は実行する順（0 から）で、カリングされたパスは -1。</summary>
public sealed record RenderGraphPassInfo(string Name, int Order, string Queue, bool IsCulled);

/// <summary>リソース 1 つ。<see cref="FirstPass"/> と <see cref="LastPass"/> は生存区間のパスの名前。使われないリソースは空。</summary>
public sealed record RenderGraphResourceInfo(string Name, string FirstPass, string LastPass);

/// <summary>パスとリソースの組の読み書き。</summary>
public sealed record RenderGraphAccessInfo(string Pass, string Resource, RenderGraphAccess Kind);

/// <summary>
/// ランタイムが送る Render Graph の情報（<c>RenderGraphSnapshot</c> の本文。<c>passes</c>、<c>resources</c>、<c>accesses</c> の 3 つの配列。FR-RG-06）。
/// </summary>
public sealed class RenderGraphSnapshotModel
{
    public IReadOnlyList<RenderGraphPassInfo> Passes { get; init; } = [];

    public IReadOnlyList<RenderGraphResourceInfo> Resources { get; init; } = [];

    public IReadOnlyList<RenderGraphAccessInfo> Accesses { get; init; } = [];

    /// <exception cref="InvalidDataException">形が正しくないとき。</exception>
    public static RenderGraphSnapshotModel Parse(string json)
    {
        try
        {
            return Parse(JsonNode.Parse(json));
        }
        catch (System.Text.Json.JsonException exception)
        {
            throw new InvalidDataException("Render Graph の情報が JSON として読めない", exception);
        }
    }

    /// <exception cref="InvalidDataException">形が正しくないとき。</exception>
    public static RenderGraphSnapshotModel Parse(JsonNode? node)
    {
        if (node is not JsonObject root)
        {
            throw new InvalidDataException("Render Graph の情報がオブジェクトではない");
        }
        return new RenderGraphSnapshotModel
        {
            Passes = Items(root, "passes")
                .Select(item => new RenderGraphPassInfo(
                    Text(item, "name"), Number(item, "order"), Text(item, "queue"), Flag(item, "culled")))
                .ToList(),
            Resources = Items(root, "resources")
                .Select(item => new RenderGraphResourceInfo(Text(item, "name"), Text(item, "firstPass"), Text(item, "lastPass")))
                .ToList(),
            Accesses = Items(root, "accesses")
                .Select(item => new RenderGraphAccessInfo(Text(item, "pass"), Text(item, "resource"), Kind(item)))
                .ToList(),
        };
    }

    private static List<JsonObject> Items(JsonObject root, string key)
    {
        if (root[key] is not JsonArray array)
        {
            throw new InvalidDataException($"Render Graph の情報に配列 \"{key}\" が無い");
        }
        return array
            .Select(item => item as JsonObject ?? throw new InvalidDataException($"\"{key}\" にオブジェクトでない要素がある"))
            .ToList();
    }

    private static string Text(JsonObject item, string key)
    {
        return item[key] is JsonValue value && value.TryGetValue<string>(out var text)
            ? text
            : throw new InvalidDataException($"文字列の項目 \"{key}\" が無い");
    }

    private static int Number(JsonObject item, string key)
    {
        return item[key] is JsonValue value && value.TryGetValue<int>(out var number)
            ? number
            : throw new InvalidDataException($"整数の項目 \"{key}\" が無い");
    }

    private static bool Flag(JsonObject item, string key)
    {
        return item[key] is JsonValue value && value.TryGetValue<bool>(out var flag)
            ? flag
            : throw new InvalidDataException($"bool の項目 \"{key}\" が無い");
    }

    private static RenderGraphAccess Kind(JsonObject item)
    {
        return Text(item, "kind") switch
        {
            "R" => RenderGraphAccess.Read,
            "W" => RenderGraphAccess.Write,
            "RW" => RenderGraphAccess.ReadWrite,
            var other => throw new InvalidDataException($"知らない読み書きの種類: {other}"),
        };
    }
}

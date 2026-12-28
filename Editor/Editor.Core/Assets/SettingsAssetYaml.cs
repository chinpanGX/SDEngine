using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// プロジェクトの設定のアセットの YAML の外枠。Unity の ProjectSettings と同じく、1 ドキュメント（<c>--- !u!番号 &amp;1</c>）で、
/// 最上位の鍵は 1 つ。どの設定の項目も知らない。
/// </summary>
internal static class SettingsAssetYaml
{
    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";

    /// <summary>
    /// <paramref name="known"/> と <paramref name="extras"/> を、<paramref name="keyOrder"/> の順に並べて書く。
    /// <paramref name="fileId"/> は、見出しの <c>&amp;</c> のあとの番号。ほかのアセットから指されるアセットだけが、1 のほかを渡す。
    /// </summary>
    public static string Write(
        int classId, string topKey, IEnumerable<KeyValuePair<string, YamlNode>> known,
        IReadOnlyList<KeyValuePair<string, YamlNode>> extras, IReadOnlyList<string> keyOrder, long fileId = 1)
    {
        // 読んだファイルの並びを保つ。並びに無い項目は、そのあとに足す（OrderBy は、同じ順位の並びを変えない）。
        var rank = keyOrder.Select((key, index) => (key, index)).ToDictionary(pair => pair.key, pair => pair.index);
        var entries = known.Concat(extras).OrderBy(entry => rank.GetValueOrDefault(entry.Key, int.MaxValue));

        var builder = new StringBuilder(Header);
        builder.Append(CultureInfo.InvariantCulture, $"--- !u!{classId} &{fileId}\n");
        builder.Append(topKey).Append(":\n");
        YamlTree.EmitEntries(builder, entries, 2);
        return builder.ToString();
    }

    /// <summary>
    /// 最上位の鍵が <paramref name="topKey"/> のドキュメント。YAML として読めないときと、1 つでないときは、
    /// <paramref name="error"/>（文と行。行に結び付かないときは 0）が作った例外を投げる。
    /// </summary>
    public static SceneYaml.Document Read(string yaml, string topKey, Func<string, int, Exception> error)
    {
        List<SceneYaml.Document> documents;
        try
        {
            documents = SceneYaml.SplitDocuments(yaml);
        }
        catch (SceneYamlException exception)
        {
            throw error(exception.Message, exception.Line);
        }
        var matches = documents.Where(d => d.TopKey == topKey).ToList();
        return matches.Count == 1 ? matches[0] : throw error($"{topKey} のドキュメントが 1 つでない（{matches.Count}）", 0);
    }

    /// <summary>書き戻すために、読んだ鍵の並びと、<paramref name="knownKeys"/> に無い項目を控える。</summary>
    public static void KeepKeys(
        YamlNode body, IReadOnlyCollection<string> knownKeys, List<KeyValuePair<string, YamlNode>> extras, List<string> keyOrder)
    {
        foreach (var entry in body.Entries)
        {
            keyOrder.Add(entry.Key);
            if (!knownKeys.Contains(entry.Key))
            {
                extras.Add(entry);
            }
        }
    }

    /// <summary>
    /// 項目が無いときと、値が空のときは <paramref name="fallback"/>。辞書か並びのときと、有限の数として読めないときは、
    /// <paramref name="error"/> が作った例外を投げる。空白と先頭の + は、C++ の std::from_chars が受けないので、ここでも受けない。
    /// </summary>
    public static float ReadFloat(YamlNode map, string key, float fallback, int line, Func<string, int, Exception> error)
    {
        if (ReadText(map, key, line, error) is not { } text)
        {
            return fallback;
        }
        const NumberStyles Style = NumberStyles.AllowLeadingSign | NumberStyles.AllowDecimalPoint | NumberStyles.AllowExponent;
        return !text.StartsWith('+') && float.TryParse(text, Style, CultureInfo.InvariantCulture, out var value) && float.IsFinite(value)
            ? value
            : throw error($"{key} が有限の数でない: {text}", line);
    }

    /// <summary>項目が無いときと、値が空のときは null。辞書か並びのときは、<paramref name="error"/> が作った例外を投げる。</summary>
    public static string? ReadText(YamlNode map, string key, int line, Func<string, int, Exception> error)
    {
        var node = map.Get(key);
        if (node is null or { Kind: YamlNodeKind.Scalar, Text.Length: 0 })
        {
            return null;
        }
        return node.Kind == YamlNodeKind.Scalar ? node.Text : throw error($"{key} が 1 つの値でない", line);
    }

    /// <summary><c>.asset</c> の種類を見分ける。</summary>
    public static bool HasTopKey(string yaml, string topKey)
    {
        return yaml.Contains("\n" + topKey + ":", StringComparison.Ordinal);
    }
}

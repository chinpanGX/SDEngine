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
    private const long FileId = 1;

    /// <summary><paramref name="known"/> と <paramref name="extras"/> を、<paramref name="keyOrder"/> の順に並べて書く。</summary>
    public static string Write(
        int classId, string topKey, IEnumerable<KeyValuePair<string, YamlNode>> known,
        IReadOnlyList<KeyValuePair<string, YamlNode>> extras, IReadOnlyList<string> keyOrder)
    {
        // 読んだファイルの並びを保つ。並びに無い項目は、そのあとに足す（OrderBy は、同じ順位の並びを変えない）。
        var rank = keyOrder.Select((key, index) => (key, index)).ToDictionary(pair => pair.key, pair => pair.index);
        var entries = known.Concat(extras).OrderBy(entry => rank.GetValueOrDefault(entry.Key, int.MaxValue));

        var builder = new StringBuilder(Header);
        builder.Append(CultureInfo.InvariantCulture, $"--- !u!{classId} &{FileId}\n");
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

    /// <summary><c>.asset</c> の種類を見分ける。</summary>
    public static bool HasTopKey(string yaml, string topKey)
    {
        return yaml.Contains("\n" + topKey + ":", StringComparison.Ordinal);
    }
}

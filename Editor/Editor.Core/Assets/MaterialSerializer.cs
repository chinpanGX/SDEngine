using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// .mat の読み書き（VYaml。D-ENG-15、D-ENG-59、D-ENG-60）。Unity と同じ外枠（<c>%YAML 1.1</c>、<c>%TAG</c>、<c>--- !u!21 &amp;2100000</c>、<c>Material:</c>）。
/// 値の書き方は D-ENG-61 (1)（色は <c>{r, g, b, a}</c>、bool は 0 / 1、enum は整数）。知らない項目は、そのまま書き戻す。
/// </summary>
public static class MaterialSerializer
{
    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";
    private const string TopKey = "Material";

    public static string Write(MaterialDocument document)
    {
        var builder = new StringBuilder(Header);
        builder.Append(CultureInfo.InvariantCulture, $"--- !u!{MaterialDocument.ClassId} &{document.FileId}\n");
        builder.Append(TopKey).Append(":\n");
        YamlTree.EmitEntries(builder, document.Body.Entries, 2);
        return builder.ToString();
    }

    /// <exception cref="MaterialException">YAML として読めない、Material のドキュメントが 1 つでない。</exception>
    public static MaterialDocument Read(string yaml, string? path = null)
    {
        List<SceneYaml.Document> documents;
        try
        {
            documents = SceneYaml.SplitDocuments(yaml.Replace("\r\n", "\n", StringComparison.Ordinal));
        }
        catch (SceneYamlException exception)
        {
            throw new MaterialException($"Material を読めない: {exception.Message}", exception);
        }
        var materials = documents.Where(document => document.ClassId == MaterialDocument.ClassId && document.TopKey == TopKey).ToList();
        if (materials.Count != 1)
        {
            throw new MaterialException($"Material のドキュメント（--- !u!21）が 1 つでない（{materials.Count}）");
        }
        var material = materials[0];
        NormalizeFloats(material.Body);
        return new MaterialDocument(material.Body, path, material.FileId);
    }

    public static MaterialDocument Load(string path)
    {
        try
        {
            return Read(File.ReadAllText(path, Encoding.UTF8), path);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            throw new MaterialException($"Material を読めない: {path}: {exception.Message}", exception);
        }
    }

    // 読み込みは、値がスカラーだけの辞書を 1 行の形（{_Metallic: 1}）にするが、Unity の m_Floats は「- _Metallic: 1」と書く。
    private static void NormalizeFloats(YamlNode body)
    {
        if (body.Get("m_SavedProperties")?.Get("m_Floats") is not { Kind: YamlNodeKind.Seq } floats)
        {
            return;
        }
        for (var i = 0; i < floats.Items.Count; i++)
        {
            if (floats.Items[i] is { Kind: YamlNodeKind.Map, Flow: true } item)
            {
                var block = YamlNode.Map(false);
                block.Entries.AddRange(item.Entries);
                floats.Items[i] = block;
            }
        }
    }
}

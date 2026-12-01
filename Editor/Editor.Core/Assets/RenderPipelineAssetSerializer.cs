using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Render Pipeline Asset のファイル（YAML）が読めない。</summary>
public sealed class RenderPipelineAssetException : Exception
{
    public RenderPipelineAssetException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// `.renderpipeline` の YAML の読み書き。Unity と同じ外枠で、1 ドキュメント
/// （<c>--- !u!114 &amp;11400000</c>、<c>MonoBehaviour:</c>、平らな <c>m_</c> の項目）。bool は 0/1、列挙は整数。
/// ランタイム側の LoadRenderPipelineAsset（Asset）が同じファイルを読む。読み書きの往復で、ファイルは同じ文字列に戻る。
/// 知らない項目は <see cref="RenderPipelineAssetDocument.Extras"/> に保ち、書き戻す。
/// </summary>
public static class RenderPipelineAssetSerializer
{
    public const string TypeName = "RenderPipelineAsset";

    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";
    private const long FileId = 11400000;
    private const int ScriptClassId = 114;

    private static readonly string[] KnownKeys =
    [
        "m_ObjectHideFlags", "m_Name", "m_TypeName", "m_RenderingPath", "m_DepthPriming", "m_Hdr", "m_HdrOutput",
        "m_RenderScale",
        "m_ShadowMaxDistance", "m_ShadowCascadeCount", "m_ShadowResolution", "m_GradingMode", "m_LutSize",
        "m_DefaultVolumeProfile", "m_ToonReceiveSsao", "m_ToonReceiveSsr", "m_RendererFeatures", "upscalerPriority",
    ];

    public static string Write(RenderPipelineAssetDocument document)
    {
        var values = document.Values;
        var entries = new List<KeyValuePair<string, YamlNode>>
        {
            new("m_ObjectHideFlags", Scalar("0")),
            new("m_Name", Scalar(document.Name)),
            new("m_TypeName", Scalar(TypeName)),
            new("m_RenderingPath", Scalar(Int(values.RenderingPath))),
            new("m_DepthPriming", Scalar(Bool(values.DepthPriming))),
            new("m_Hdr", Scalar(Bool(values.Hdr))),
            new("m_HdrOutput", Scalar(Int(values.HdrOutput))),
            new("m_RenderScale", Scalar(Float(values.RenderScale))),
            new("m_ShadowMaxDistance", Scalar(Float(values.ShadowMaxDistance))),
            new("m_ShadowCascadeCount", Scalar(Int(values.ShadowCascadeCount))),
            new("m_ShadowResolution", Scalar(Int(values.ShadowResolution))),
            new("m_GradingMode", Scalar(Int(values.GradingMode))),
            new("m_LutSize", Scalar(Int(values.LutSize))),
            new("m_DefaultVolumeProfile", Reference(values.DefaultVolumeProfile)),
            new("m_ToonReceiveSsao", Scalar(Bool(values.ToonReceiveSsao))),
            new("m_ToonReceiveSsr", Scalar(Bool(values.ToonReceiveSsr))),
        };
        var features = YamlNode.Seq(false);
        foreach (var feature in values.RendererFeatures)
        {
            var item = YamlNode.Map(false);
            item.Entries.Add(new("name", Scalar(feature.Name)));
            item.Entries.Add(new("enabled", Scalar(Bool(feature.Enabled))));
            features.Items.Add(item);
        }
        entries.Add(new("m_RendererFeatures", features));
        // 既定の並びは、読んだファイルに無ければ書かない（既存のファイルを、開いて保存しただけで変えない）。
        if (document.KeyOrder.Contains("upscalerPriority") || !values.UpscalerPriority.SequenceEqual(RenderPipelineAssetOptions.DefaultUpscalerPriority))
        {
            var priority = YamlNode.Seq(true);
            foreach (var kind in values.UpscalerPriority)
            {
                priority.Items.Add(Scalar(Int(kind)));
            }
            entries.Add(new("upscalerPriority", priority));
        }
        entries.AddRange(document.Extras);
        if (document.KeyOrder.Count > 0)
        {
            // 読んだファイルの並びを保つ（知らない項目を末尾に寄せない）。並びに無い項目（新しい項目）は、そのあとに足す。
            var rank = document.KeyOrder.Select((key, index) => (key, index)).ToDictionary(pair => pair.key, pair => pair.index);
            entries = entries
                .Select((entry, index) => (entry, index))
                .OrderBy(pair => rank.TryGetValue(pair.entry.Key, out var r) ? r : int.MaxValue)
                .ThenBy(pair => pair.index)
                .Select(pair => pair.entry)
                .ToList();
        }

        var builder = new StringBuilder(Header);
        builder.Append(CultureInfo.InvariantCulture, $"--- !u!{ScriptClassId} &{FileId}\n");
        builder.Append("MonoBehaviour:\n");
        YamlTree.EmitEntries(builder, entries, 2);
        return builder.ToString();
    }

    /// <exception cref="RenderPipelineAssetException">ファイルの形が違う、値が読めないとき。</exception>
    public static RenderPipelineAssetDocument ReadFile(string path)
    {
        return Read(File.ReadAllText(path), path);
    }

    /// <exception cref="RenderPipelineAssetException">ファイルの形が違う、値が読めないとき。</exception>
    public static RenderPipelineAssetDocument Read(string yaml, string? path = null)
    {
        List<SceneYaml.Document> documents;
        try
        {
            documents = SceneYaml.SplitDocuments(yaml);
        }
        catch (SceneYamlException exception)
        {
            throw new RenderPipelineAssetException(exception.Message, exception.Line);
        }
        var matches = documents.Where(d => d.ClassId == ScriptClassId && d.Body.GetText("m_TypeName") == TypeName).ToList();
        if (matches.Count != 1)
        {
            throw new RenderPipelineAssetException($"{TypeName} のドキュメント（m_TypeName が {TypeName} の 114）が 1 つでない（{matches.Count}）");
        }
        var body = matches[0].Body;
        var line = matches[0].Line;
        var defaults = new RenderPipelineAssetValues();
        var values = new RenderPipelineAssetValues
        {
            RenderingPath = ReadInt(body, "m_RenderingPath", defaults.RenderingPath, line),
            DepthPriming = ReadBool(body, "m_DepthPriming", defaults.DepthPriming, line),
            Hdr = ReadBool(body, "m_Hdr", defaults.Hdr, line),
            HdrOutput = ReadInt(body, "m_HdrOutput", defaults.HdrOutput, line),
            RenderScale = ReadFloat(body, "m_RenderScale", defaults.RenderScale, line),
            ShadowMaxDistance = ReadFloat(body, "m_ShadowMaxDistance", defaults.ShadowMaxDistance, line),
            ShadowCascadeCount = ReadInt(body, "m_ShadowCascadeCount", defaults.ShadowCascadeCount, line),
            ShadowResolution = ReadInt(body, "m_ShadowResolution", defaults.ShadowResolution, line),
            GradingMode = ReadInt(body, "m_GradingMode", defaults.GradingMode, line),
            LutSize = ReadInt(body, "m_LutSize", defaults.LutSize, line),
            DefaultVolumeProfile = ReadReference(body.Get("m_DefaultVolumeProfile"), line),
            ToonReceiveSsao = ReadBool(body, "m_ToonReceiveSsao", defaults.ToonReceiveSsao, line),
            ToonReceiveSsr = ReadBool(body, "m_ToonReceiveSsr", defaults.ToonReceiveSsr, line),
            RendererFeatures = body.Get("m_RendererFeatures") is { } list ? list.Items.Select(ReadRendererFeature).ToList() : [],
            UpscalerPriority = body.Get("upscalerPriority") is { } order ? ReadIntList(order, "upscalerPriority", line) : defaults.UpscalerPriority,
        };
        var document = new RenderPipelineAssetDocument(path, values);
        foreach (var entry in body.Entries)
        {
            document.KeyOrder.Add(entry.Key);
            if (!KnownKeys.Contains(entry.Key))
            {
                document.Extras.Add(entry);
            }
        }
        return document;
    }

    private static List<int> ReadIntList(YamlNode node, string key, int line)
    {
        var result = new List<int>();
        foreach (var item in node.Items)
        {
            if (!int.TryParse(item.Text, NumberStyles.Integer, CultureInfo.InvariantCulture, out var value))
            {
                throw new RenderPipelineAssetException($"{key} の値が整数でない: {item.Text}", line);
            }
            result.Add(value);
        }
        return result;
    }

    // 要素は { name, enabled } の map（D-EDT-41）。名前だけの古い形と、enabled の無い要素は有効として読む。
    private static RendererFeature ReadRendererFeature(YamlNode item)
    {
        if (item.Kind != YamlNodeKind.Map)
        {
            return new RendererFeature(item.Text);
        }
        var enabled = !int.TryParse(item.GetText("enabled"), NumberStyles.Integer, CultureInfo.InvariantCulture, out var value) || value != 0;
        return new RendererFeature(item.GetText("name") ?? string.Empty, enabled);
    }

    private static YamlNode Scalar(string text)
    {
        return YamlNode.Scalar(text);
    }

    private static string Int(int value)
    {
        return value.ToString(CultureInfo.InvariantCulture);
    }

    private static string Bool(bool value)
    {
        return value ? "1" : "0";
    }

    private static string Float(float value)
    {
        return value.ToString("R", CultureInfo.InvariantCulture);
    }

    private static YamlNode Reference(RenderPipelineAssetReference? reference)
    {
        var node = YamlNode.Map(true);
        node.Entries.Add(new("fileID", Scalar(reference is null ? "0" : reference.FileId.ToString(CultureInfo.InvariantCulture))));
        if (reference is not null)
        {
            node.Entries.Add(new("guid", Scalar(reference.Guid)));
            node.Entries.Add(new("type", Scalar("2")));
        }
        return node;
    }

    private static RenderPipelineAssetReference? ReadReference(YamlNode? node, int line)
    {
        if (node is null || node.Get("guid")?.Text is not { Length: > 0 } guid || guid.All(c => c == '0'))
        {
            return null;
        }
        if (!long.TryParse(node.GetText("fileID"), NumberStyles.Integer, CultureInfo.InvariantCulture, out var fileId))
        {
            throw new RenderPipelineAssetException("m_DefaultVolumeProfile の fileID が整数でない", line);
        }
        return new RenderPipelineAssetReference(fileId, guid);
    }

    private static int ReadInt(YamlNode body, string key, int fallback, int line)
    {
        if (body.GetText(key) is not { } text)
        {
            return fallback;
        }
        return int.TryParse(text, NumberStyles.Integer, CultureInfo.InvariantCulture, out var value)
            ? value
            : throw new RenderPipelineAssetException($"{key} が整数でない: {text}", line);
    }

    private static float ReadFloat(YamlNode body, string key, float fallback, int line)
    {
        if (body.GetText(key) is not { } text)
        {
            return fallback;
        }
        return float.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var value)
            ? value
            : throw new RenderPipelineAssetException($"{key} が数でない: {text}", line);
    }

    private static bool ReadBool(YamlNode body, string key, bool fallback, int line)
    {
        return ReadInt(body, key, fallback ? 1 : 0, line) != 0;
    }
}

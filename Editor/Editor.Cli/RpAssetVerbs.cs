using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Cli;

/// <summary>
/// Render Pipeline Asset の操作（<c>rpasset</c> のグループ）。読み書きはエディタと同じ <see cref="RenderPipelineAssetDocument"/> と
/// <see cref="RenderPipelineAssetCommands"/> で行う。項目は Inspector と同じで、名前は camelCase、列挙は名前の文字列。
/// 値が合わないときは <see cref="CliException"/> にして、ファイルを書かない。
/// </summary>
public static class RpAssetVerbs
{
    private static readonly int[] s_cascadeCounts = [1, 2, 3, 4];
    private static readonly int[] s_lutSizes = [16, 32, 64];

    // 書ける項目の表（名前、今の値の JSON、JSON から新しい値を作る関数）。並びは Inspector と同じ。
    private static readonly (string Name, Func<RenderPipelineAssetValues, JsonNode?> Get,
        Func<RenderPipelineAssetValues, JsonNode?, RenderPipelineAssetValues> Set)[] s_fields =
    [
        ("renderingPath", v => ChoiceJson(RenderPipelineAssetOptions.RenderingPaths, v.RenderingPath),
            (v, n) => v with { RenderingPath = ReadChoice(n, RenderPipelineAssetOptions.RenderingPaths) }),
        ("depthPriming", v => v.DepthPriming, (v, n) => v with { DepthPriming = ReadBool(n) }),
        ("hdr", v => v.Hdr, (v, n) => v with { Hdr = ReadBool(n) }),
        ("hdrOutput", v => ChoiceJson(RenderPipelineAssetOptions.HdrOutputs, v.HdrOutput),
            (v, n) => v with { HdrOutput = ReadChoice(n, RenderPipelineAssetOptions.HdrOutputs) }),
        ("renderScale", v => v.RenderScale, (v, n) => v with { RenderScale = ReadFloat(n, 0.1f, 2.0f) }),
        ("shadowMaxDistance", v => v.ShadowMaxDistance, (v, n) => v with { ShadowMaxDistance = ReadFloat(n, 0.0f, 100000.0f) }),
        ("shadowCascadeCount", v => v.ShadowCascadeCount, (v, n) => v with { ShadowCascadeCount = ReadInt(n, s_cascadeCounts) }),
        ("shadowResolution", v => v.ShadowResolution,
            (v, n) => v with { ShadowResolution = ReadInt(n, RenderPipelineAssetOptions.ShadowResolutions) }),
        ("gradingMode", v => ChoiceJson(RenderPipelineAssetOptions.GradingModes, v.GradingMode),
            (v, n) => v with { GradingMode = ReadChoice(n, RenderPipelineAssetOptions.GradingModes) }),
        ("lutSize", v => v.LutSize, (v, n) => v with { LutSize = ReadInt(n, s_lutSizes) }),
        ("defaultVolumeProfile", v => ReferenceJson(v.DefaultVolumeProfile), (v, n) => v with { DefaultVolumeProfile = ReadReference(n) }),
        ("toonReceiveSsao", v => v.ToonReceiveSsao, (v, n) => v with { ToonReceiveSsao = ReadBool(n) }),
        ("toonReceiveSsr", v => v.ToonReceiveSsr, (v, n) => v with { ToonReceiveSsr = ReadBool(n) }),
    ];

    /// <summary><c>rpasset list &lt;Asset&gt;</c>: 値の一覧を返す。</summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        return AssetJson(context, source, Load(source));
    }

    /// <summary><c>rpasset set &lt;Asset&gt; &lt;名前&gt; &lt;値&gt;</c>: 1 つの項目を書く（値は JSON）。</summary>
    public static JsonNode Set(CliContext context, CliArguments arguments)
    {
        var name = arguments.Positionals[1];
        var field = s_fields.FirstOrDefault(f => f.Name == name);
        if (field.Name is null)
        {
            throw new CliException($"書ける項目でない: {name}");
        }
        var value = JsonNode.Parse(arguments.Positionals[2]);
        var source = context.Resolve(arguments.Positionals[0]);
        var document = Load(source);
        // 書き換えを先に作って値を検査し、合わなければ文書もファイルも変えない。
        var changed = field.Set(document.Values, value);
        RenderPipelineAssetCommands.Set(document, name, _ => changed).Do();
        var target = context.OutputPath(source);
        if (target == source)
        {
            document.Save();
        }
        else
        {
            // Path は読み込み元のままなので、--out には Save と同じ手順（UTF-8、BOM なし。一時ファイルに書いてから置き換える）で書く。
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            var temporary = target + ".tmp";
            File.WriteAllText(temporary, RenderPipelineAssetSerializer.Write(document), new UTF8Encoding(false));
            File.Move(temporary, target, overwrite: true);
        }
        return AssetJson(context, target, document);
    }

    private static RenderPipelineAssetDocument Load(string path)
    {
        return File.Exists(path) ? RenderPipelineAssetSerializer.ReadFile(path) : throw new CliException($"ファイルが無い: {path}");
    }

    private static JsonObject AssetJson(CliContext context, string path, RenderPipelineAssetDocument document)
    {
        var values = new JsonObject();
        foreach (var field in s_fields)
        {
            values[field.Name] = field.Get(document.Values);
        }
        // 次の 2 つは Inspector では並べ替えと切り替えの欄で、set では書けない（list で見るだけ）。
        values["upscalerPriority"] = new JsonArray([.. document.Values.UpscalerPriority
            .Select(i => (JsonNode?)JsonValue.Create(RenderPipelineAssetOptions.Upscalers[i]))]);
        values["rendererFeatures"] = new JsonArray([.. document.Values.RendererFeatures
            .Select(f => (JsonNode?)new JsonObject { ["name"] = f.Name, ["enabled"] = f.Enabled })]);
        return new JsonObject { ["path"] = context.Display(path), ["values"] = values };
    }

    // 知らない番号のファイルでも list は失敗させず、番号のまま返す。
    private static JsonNode ChoiceJson(IReadOnlyList<string> names, int index)
    {
        return index >= 0 && index < names.Count ? names[index] : index;
    }

    private static JsonObject? ReferenceJson(RenderPipelineAssetReference? reference)
    {
        return reference is null ? null : new JsonObject { ["guid"] = reference.Guid, ["fileId"] = reference.FileId };
    }

    private static bool ReadBool(JsonNode? node)
    {
        return node is JsonValue value && value.TryGetValue<bool>(out var result) ? result : throw Mismatch(node, "true か false");
    }

    private static int ReadChoice(JsonNode? node, IReadOnlyList<string> names)
    {
        var index = node is JsonValue value && value.TryGetValue<string>(out var text) ? names.ToList().IndexOf(text) : -1;
        return index >= 0 ? index : throw Mismatch(node, string.Join(", ", names));
    }

    private static float ReadFloat(JsonNode? node, float min, float max)
    {
        return node is JsonValue value && value.GetValueKind() == JsonValueKind.Number
            && value.GetValue<float>() is var number && number >= min && number <= max
            ? number
            : throw Mismatch(node, $"{min} から {max} の数");
    }

    private static int ReadInt(JsonNode? node, IReadOnlyList<int> choices)
    {
        return node is JsonValue value && value.TryGetValue<int>(out var number) && choices.Contains(number)
            ? number
            : throw Mismatch(node, string.Join(", ", choices));
    }

    private static RenderPipelineAssetReference? ReadReference(JsonNode? node)
    {
        if (node is null)
        {
            return null;
        }
        return node is JsonObject reference
            && reference["guid"] is JsonValue guid && guid.TryGetValue<string>(out var text) && text.Length > 0
            && reference["fileId"] is JsonValue fileId && fileId.TryGetValue<long>(out var id)
            ? new RenderPipelineAssetReference(id, text)
            : throw Mismatch(node, "null か {\"guid\", \"fileId\"}");
    }

    private static CliException Mismatch(JsonNode? node, string expected)
    {
        return new CliException($"値が合わない（{expected} が要る）: {node?.ToJsonString() ?? "null"}");
    }
}

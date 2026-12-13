using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;

namespace SDEngine.Editor.Cli;

/// <summary>
/// Material の操作（<c>material</c> のグループ）。読み書きはエディタと同じ <see cref="MaterialDocument"/> で行う。
/// プロパティの名前と種類は、Inspector と同じ <see cref="LitMaterialProperties"/> の表から取る（MToon の .mat も Inspector は Lit の表）。
/// 値が合わないときは <see cref="CliException"/> にして、ファイルを書かない。
/// </summary>
public static class MaterialVerbs
{
    private const string FloatType = "float";
    private const string ColorType = "color";
    private const string TextureType = "texture";

    /// <summary><c>material list &lt;マテリアル&gt;</c>: シェーダと、プロパティ（名前、種類、値）の一覧を返す。</summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        var document = Load(context.Resolve(arguments.Positionals[0]));
        var properties = new JsonArray();
        foreach (var name in LitMaterialProperties.TextureNames
            .Concat(LitMaterialProperties.FloatDefaults.Keys)
            .Concat(LitMaterialProperties.ColorDefaults.Keys))
        {
            properties.Add(PropertyJson(document, name));
        }
        // 知らないシェーダは名前が無いので、GUID をそのまま返す。
        var shader = MaterialInspectorRegistry.NameOf(document.ShaderGuid) ?? document.ShaderGuid;
        return new JsonObject { ["shader"] = shader, ["properties"] = properties };
    }

    /// <summary>
    /// <c>material set &lt;マテリアル&gt; &lt;名前&gt; &lt;値&gt;</c>: プロパティの値を書く。値は JSON（float は数、色は <c>[r,g,b,a]</c>、
    /// テクスチャは <c>{"guid","fileId"}</c> か null）。書いたあとのプロパティを返す。
    /// </summary>
    public static JsonNode Set(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var document = Load(source);
        var name = arguments.Positionals[1];
        var text = arguments.Positionals[2];
        var type = TypeOf(name);
        var value = JsonNode.Parse(text);
        switch (type)
        {
            case FloatType:
                document.SetFloat(name, ReadFloat(value) ?? throw BadValue(name, text));
                break;
            case ColorType:
                document.SetColor(name, ReadColor(value) ?? throw BadValue(name, text));
                break;
            default:
                document.SetTexture(name, ReadTexture(value) ?? throw BadValue(name, text));
                break;
        }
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
            File.WriteAllText(temporary, MaterialSerializer.Write(document), new UTF8Encoding(false));
            File.Move(temporary, target, overwrite: true);
        }
        return PropertyJson(document, name);
    }

    private static MaterialDocument Load(string path)
    {
        return File.Exists(path) ? MaterialSerializer.Load(path) : throw new CliException($"ファイルが無い: {path}");
    }

    /// <summary>プロパティの種類。表に無ければ <see cref="CliException"/>。</summary>
    private static string TypeOf(string name)
    {
        if (LitMaterialProperties.FloatDefaults.ContainsKey(name))
        {
            return FloatType;
        }
        if (LitMaterialProperties.ColorDefaults.ContainsKey(name))
        {
            return ColorType;
        }
        return LitMaterialProperties.TextureNames.Contains(name) ? TextureType : throw new CliException($"プロパティが無い: {name}");
    }

    private static JsonObject PropertyJson(MaterialDocument document, string name)
    {
        var type = TypeOf(name);
        JsonNode? value = type switch
        {
            FloatType => document.GetFloat(name),
            ColorType => ColorJson(document.GetColor(name)),
            _ => TextureJson(document.GetTexture(name)),
        };
        return new JsonObject { ["name"] = name, ["type"] = type, ["value"] = value };
    }

    private static JsonArray ColorJson(MaterialColor color) => [color.R, color.G, color.B, color.A];

    private static JsonObject? TextureJson(MaterialTexture texture)
    {
        return texture.IsNone ? null : new JsonObject { ["guid"] = texture.Guid, ["fileId"] = texture.FileId };
    }

    private static float? ReadFloat(JsonNode? node)
    {
        return node is JsonValue value && value.GetValueKind() == JsonValueKind.Number ? value.GetValue<float>() : null;
    }

    private static MaterialColor? ReadColor(JsonNode? node)
    {
        if (node is not JsonArray { Count: 4 } array)
        {
            return null;
        }
        var channels = array.Select(ReadFloat).ToArray();
        return channels.All(c => c.HasValue)
            ? new MaterialColor(channels[0]!.Value, channels[1]!.Value, channels[2]!.Value, channels[3]!.Value)
            : null;
    }

    // null はテクスチャを外す。参照は 32 桁の 16 進数の GUID と、整数の fileId。
    private static MaterialTexture? ReadTexture(JsonNode? node)
    {
        if (node is null)
        {
            return MaterialTexture.None;
        }
        if (node is JsonObject obj
            && obj["guid"] is JsonValue guidValue && guidValue.GetValueKind() == JsonValueKind.String
            && guidValue.GetValue<string>() is { Length: 32 } guid && guid.All(char.IsAsciiHexDigit)
            && obj["fileId"] is JsonValue fileIdValue && fileIdValue.GetValueKind() == JsonValueKind.Number
            && fileIdValue.TryGetValue<long>(out var fileId))
        {
            return new MaterialTexture(guid, fileId);
        }
        return null;
    }

    private static CliException BadValue(string name, string text) => new($"プロパティの種類に合わない値: {name} {text}");
}

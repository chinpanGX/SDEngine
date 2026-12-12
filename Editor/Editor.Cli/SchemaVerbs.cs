using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Cli;

/// <summary>
/// 型情報の問い合わせ（<c>schema</c>）。正は出力に写した schema.json で、<see cref="SchemaDocument"/> で読む。
/// プロジェクトのファイルは読まない。
/// </summary>
public static class SchemaVerbs
{
    /// <summary>
    /// <c>schema [&lt;型&gt;]</c>: コンポーネントと Volume のオーバーライドの型とフィールド、列挙を返す。
    /// 型を渡すと、その型だけを返す（列挙は全部）。無い型は <see cref="CliException"/>。
    /// </summary>
    public static JsonNode Show(CliContext context, CliArguments arguments)
    {
        var schema = context.Schema;
        IEnumerable<ComponentSchema> components = schema.Components;
        IEnumerable<ComponentSchema> volumeOverrides = schema.VolumeOverrides;
        if (arguments.Positionals.Count > 0)
        {
            var name = arguments.Positionals[0];
            var component = schema.FindComponent(name);
            var volumeOverride = schema.FindVolumeOverride(name);
            if (component is null && volumeOverride is null)
            {
                throw new CliException($"知らない型: {name}");
            }
            components = component is null ? [] : [component];
            volumeOverrides = volumeOverride is null ? [] : [volumeOverride];
        }
        return new JsonObject
        {
            ["components"] = new JsonArray([.. components.Select(type => TypeJson(schema, type, "fields"))]),
            ["volumeOverrides"] = new JsonArray([.. volumeOverrides.Select(type => TypeJson(schema, type, "parameters"))]),
            ["enums"] = new JsonArray([.. schema.Enums.Select(e => (JsonNode)new JsonObject
            {
                ["name"] = e.Name,
                ["values"] = new JsonArray([.. e.Values.Select(v => (JsonNode)new JsonObject { ["name"] = v.Name, ["value"] = v.Value })]),
            })]),
        };
    }

    private static JsonNode TypeJson(SchemaDocument schema, ComponentSchema type, string fieldsKey)
    {
        return new JsonObject
        {
            ["type"] = type.TypeName,
            [fieldsKey] = new JsonArray([.. type.Fields.Select(field => FieldJson(schema, field))]),
        };
    }

    private static JsonNode FieldJson(SchemaDocument schema, FieldSchema field)
    {
        var json = new JsonObject { ["name"] = field.Name, ["type"] = field.FieldType };
        // 範囲は meta の range を先に見て、無ければ min と max の書かれたほうだけを返す。
        var meta = field.Meta;
        if (meta.Range is var (min, max))
        {
            json["range"] = new JsonObject { ["min"] = min, ["max"] = max };
        }
        else if (meta.Min is not null || meta.Max is not null)
        {
            var range = new JsonObject();
            if (meta.Min is { } onlyMin)
            {
                range["min"] = onlyMin;
            }
            if (meta.Max is { } onlyMax)
            {
                range["max"] = onlyMax;
            }
            json["range"] = range;
        }
        if (field.EnumName is { } enumName)
        {
            var values = schema.FindEnum(enumName)?.Values.Select(v => (JsonNode)JsonValue.Create(v.Name)) ?? [];
            json["enum"] = new JsonArray([.. values]);
        }
        if (field.Reference is { } reference)
        {
            json["reference"] = new JsonObject
            {
                ["kind"] = reference.Kind == ReferenceKind.Asset ? "asset" : "entity",
                ["assetType"] = reference.AssetType,
                ["requiredComponents"] = new JsonArray([.. reference.RequiredComponents.Select(c => (JsonNode)JsonValue.Create(c))]),
            };
        }
        // 配列の要素の型（要素が列挙や参照のとき、その情報はここにある）。
        if (field.Element is { } element)
        {
            json["element"] = FieldJson(schema, element);
        }
        return json;
    }
}

using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Data;

/// <summary>
/// ファイルに書いてあって型情報が知らないものの控え。
/// 未知のコンポーネント（全項目）と、型情報から無くなったフィールドを、書き戻すために持つ。
/// </summary>
internal sealed class FileExtras
{
    /// <summary>型情報に無いコンポーネントのクラス ID。型情報があるときは null。</summary>
    public int? ClassId { get; init; }

    public int? SerializedVersion { get; init; }

    public List<KeyValuePair<string, YamlNode>> Items { get; } = [];
}

/// <summary>
/// コンポーネントの汎用の入れ物: 型の名前と、項目名から値への表。
/// 値は型情報の既定値と同じ形の JsonNode で、コンポーネントごとの C# のクラスは作らない。
/// </summary>
public sealed class ComponentData
{
    private static long s_lastRevision;

    private readonly Dictionary<string, JsonNode?> _values = [];

    public ComponentData(string typeName)
    {
        TypeName = typeName;
        Revision = NextRevision();
    }

    /// <summary>
    /// 変更の世代番号。作ったときと、<see cref="Set"/>、<see cref="Touch"/> のたびに、プロセスの中で重ならない新しい番号になる。
    /// digest のキャッシュ（<see cref="Sync.SceneDigestCache"/>）が、変わったエンティティだけ計算し直すために読む。
    /// </summary>
    public long Revision { get; private set; }

    public string TypeName { get; }

    public IReadOnlyDictionary<string, JsonNode?> Values => _values;

    internal FileExtras? Extras { get; set; }

    /// <summary>型情報の既定値で、全フィールドを埋める。</summary>
    /// <exception cref="KeyNotFoundException">型情報に無い型名のとき。</exception>
    public static ComponentData CreateDefault(SchemaDocument schema, string typeName)
    {
        var component = schema.FindComponent(typeName)
            ?? throw new KeyNotFoundException($"型情報に無いコンポーネント: {typeName}");
        var data = new ComponentData(typeName);
        foreach (var field in component.Fields)
        {
            // 既定値のノードは型情報が持っているので、共有しないよう複製して持つ。
            data._values[field.Name] = field.DefaultValue?.DeepClone();
        }
        return data;
    }

    /// <summary>無いフィールドは null。</summary>
    public JsonNode? Get(string field)
    {
        return _values.GetValueOrDefault(field);
    }

    public void Set(string field, JsonNode? value)
    {
        _values[field] = value;
        Revision = NextRevision();
    }

    /// <summary>
    /// <see cref="Get"/> で取った JsonNode の中を直接書き換えたときに呼ぶ（<see cref="Set"/> を通らないので、
    /// 世代番号を進めないと digest のキャッシュが古いままになる）。
    /// </summary>
    public void Touch()
    {
        Revision = NextRevision();
    }

    private static long NextRevision()
    {
        return Interlocked.Increment(ref s_lastRevision);
    }

    /// <summary>値を複製した、別の入れ物にする。Undo と、エンティティの複製に使う。</summary>
    public ComponentData Clone()
    {
        var copy = new ComponentData(TypeName);
        foreach (var (name, value) in _values)
        {
            copy._values[name] = value?.DeepClone();
        }
        if (Extras is not null)
        {
            var extras = new FileExtras { ClassId = Extras.ClassId, SerializedVersion = Extras.SerializedVersion };
            extras.Items.AddRange(Extras.Items);
            copy.Extras = extras;
        }
        return copy;
    }

    /// <summary>型情報で検証する。問題の説明の並びを返し、問題が無ければ空。</summary>
    public IReadOnlyList<string> Validate(SchemaDocument schema)
    {
        var component = schema.FindComponent(TypeName);
        if (component is null)
        {
            return [$"型情報に無いコンポーネント: {TypeName}"];
        }

        var problems = new List<string>();
        foreach (var (name, value) in _values)
        {
            var field = component.FindField(name);
            if (field is null)
            {
                problems.Add($"{TypeName}.{name}: 型情報に無いフィールド");
                continue;
            }
            if (SchemaValueCheck.Describe(schema, field, value) is { } problem)
            {
                problems.Add($"{TypeName}.{name}: {problem}");
            }
        }
        return problems;
    }
}

/// <summary>型情報のフィールドの型（ftype）と、JSON の値の形が合っているかを調べる。</summary>
internal static class SchemaValueCheck
{
    /// <summary>
    /// JsonNode の数を double で読む。コードで作った値（int、float など）は型のまま持たれていて、
    /// GetValue&lt;double&gt; では読めないので、型ごとに試す。
    /// </summary>
    public static bool TryGetNumber(JsonNode? node, out double number)
    {
        number = 0;
        if (node is not JsonValue value)
        {
            return false;
        }
        if (value.TryGetValue(out double asDouble))
        {
            number = asDouble;
            return true;
        }
        if (value.TryGetValue(out float asFloat))
        {
            number = asFloat;
            return true;
        }
        if (value.TryGetValue(out long asLong))
        {
            number = asLong;
            return true;
        }
        if (value.TryGetValue(out int asInt))
        {
            number = asInt;
            return true;
        }
        return false;
    }

    /// <summary>
    /// 参照の fileID を読む。fileID は符号付き 64 bit 整数。double を通すと 2^53 を超える値が丸められて
    /// 別のオブジェクトを指すので、long のまま読む。整数でない値と、long に入らない値は偽。
    /// </summary>
    public static bool TryGetFileId(JsonNode? node, out long fileId)
    {
        fileId = 0;
        if (node is JsonValue value && value.TryGetValue<long>(out var exact))
        {
            fileId = exact;
            return true;
        }
        if (!TryGetNumber(node, out var number) || !double.IsFinite(number) || number != Math.Floor(number)
            || number < long.MinValue || number >= long.MaxValue)
        {
            return false;
        }
        fileId = (long)number;
        return true;
    }

    private static bool IsNumber(JsonNode? node)
    {
        return TryGetNumber(node, out var number) && double.IsFinite(number);
    }

    private static bool IsInteger(JsonNode? node)
    {
        return TryGetNumber(node, out var number) && double.IsFinite(number) && number == Math.Floor(number);
    }

    private static bool IsNumberArray(JsonNode? node, int count)
    {
        return node is JsonArray array && array.Count == count && array.All(IsNumber);
    }

    /// <summary>合っていれば null、違えば理由。</summary>
    public static string? Describe(SchemaDocument schema, FieldSchema field, JsonNode? value)
    {
        switch (field.FieldType)
        {
            case "bool":
                return value is JsonValue flag && flag.TryGetValue<bool>(out _) ? null : "bool でない";
            case "int" or "layerMask":
                return IsInteger(value) ? null : "整数でない";
            case "float":
                return IsNumber(value) ? null : "数でない";
            case "vec2":
                return IsNumberArray(value, 2) ? null : "数 2 つの配列でない";
            case "vec3":
                return IsNumberArray(value, 3) ? null : "数 3 つの配列でない";
            case "vec4" or "quat" or "color":
                return IsNumberArray(value, 4) ? null : "数 4 つの配列でない";
            case "string":
                return value is JsonValue text && text.TryGetValue<string>(out _) ? null : "文字列でない";
            case "enum":
                return DescribeEnum(schema, field, value);
            case "ref":
                return DescribeReference(field, value);
            case "list":
                return DescribeList(schema, field, value);
            case "curve":
                return value is null ? "null" : null;
            case "gradient":
                try
                {
                    _ = Assets.GradientData.FromJson(value);
                    return null;
                }
                catch (InvalidDataException exception)
                {
                    return exception.Message;
                }
            case "struct":
                return DescribeStruct(schema, field, value);
            default:
                return $"知らないフィールドの型: {field.FieldType}";
        }
    }

    // オブジェクトで、型情報の項目が全部あって値が合い、知らない項目が無いこと。
    private static string? DescribeStruct(SchemaDocument schema, FieldSchema field, JsonNode? value)
    {
        if ((field.StructName is null ? null : schema.FindStruct(field.StructName)) is not { } info)
        {
            return $"構造体が型情報に無い: {field.StructName}";
        }
        if (value is not JsonObject members)
        {
            return "オブジェクトでない";
        }
        if (members.Select(member => member.Key).FirstOrDefault(name => info.Fields.All(candidate => candidate.Name != name)) is { } unknown)
        {
            return $"知らない項目がある: {unknown}";
        }
        foreach (var member in info.Fields)
        {
            if (!members.ContainsKey(member.Name))
            {
                return $"項目が無い: {member.Name}";
            }
            if (Describe(schema, member, members[member.Name]) is { } reason)
            {
                return $"{member.Name}: {reason}";
            }
        }
        return null;
    }

    // 要素の型が分かれば、要素ごとに調べる。分からなければ、配列かどうかだけ。
    private static string? DescribeList(SchemaDocument schema, FieldSchema field, JsonNode? value)
    {
        if (value is not JsonArray items)
        {
            return "配列でない";
        }
        if (field.Element is null)
        {
            return null;
        }
        for (var index = 0; index < items.Count; index++)
        {
            if (Describe(schema, field.Element, items[index]) is { } problem)
            {
                return $"[{index}]: {problem}";
            }
        }
        return null;
    }

    private static string? DescribeEnum(SchemaDocument schema, FieldSchema field, JsonNode? value)
    {
        var info = field.EnumName is null ? null : schema.FindEnum(field.EnumName);
        if (info is null)
        {
            return $"型情報に無い enum: {field.EnumName}";
        }
        if (value is not JsonValue text || !text.TryGetValue<string>(out var name))
        {
            return "enum の名前（文字列）でない";
        }
        return info.Values.Any(entry => entry.Name == name) ? null : $"{info.Name} に無い値: {name}";
    }

    private static string? DescribeReference(FieldSchema field, JsonNode? value)
    {
        if (value is null)
        {
            return null;
        }
        if (value is not JsonObject reference)
        {
            return "参照でない";
        }
        if (field.Reference?.Kind == ReferenceKind.Entity)
        {
            return reference["entity"] is JsonValue id && id.TryGetValue<string>(out var text) && EntityId.TryParse(text, out _)
                ? null
                : "entity に GUID（ハイフンなし小文字 32 桁）が要る";
        }
        var hasGuid = reference["guid"] is JsonValue guid && guid.TryGetValue<string>(out var guidText)
            && EntityId.TryParse(guidText, out _);
        return hasGuid && IsInteger(reference["fileID"]) ? null : "guid と fileID が要る";
    }
}

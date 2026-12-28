using System.Text.Json.Nodes;

namespace SDEngine.Editor.Core.Schema;

public enum ReferenceKind
{
    Asset,
    Entity,
}

public enum FieldConditionOperator
{
    Equal,
    NotEqual,
    In,
    And,
    Or,
}

/// <summary>参照フィールドの種類。Inspector のピッカーの絞り込みとドロップの受け入れに使う。</summary>
public sealed record ReferenceSchema(ReferenceKind Kind, string AssetType, IReadOnlyList<string> RequiredComponents);

/// <summary>型情報の meta。書かれていない項目は null か空。</summary>
public sealed class FieldMetaSchema
{
    internal FieldMetaSchema(JsonObject? meta)
    {
        Min = SchemaJson.OptionalFloat(meta, "min");
        Max = SchemaJson.OptionalFloat(meta, "max");
        if (meta?["range"] is JsonArray { Count: 2 } range)
        {
            Range = ((float)range[0]!.GetValue<double>(), (float)range[1]!.GetValue<double>());
        }
        Tooltip = SchemaJson.OptionalString(meta, "tooltip");
        Header = SchemaJson.OptionalString(meta, "header");
        HideInInspector = SchemaJson.OptionalBool(meta, "hideInInspector");
        Hdr = SchemaJson.OptionalBool(meta, "hdr");
        ShowAlpha = SchemaJson.OptionalBool(meta, "showAlpha");
        Multiline = SchemaJson.OptionalBool(meta, "multiline");
        Unit = SchemaJson.OptionalString(meta, "unit");
        Step = SchemaJson.OptionalFloat(meta, "step");
        EnumLabels = meta?["enumLabels"] is JsonArray labels ? [.. labels.Select(label => label!.GetValue<string>())] : [];
        DisplayName = SchemaJson.OptionalString(meta, "displayName");
        OmitDefault = SchemaJson.OptionalBool(meta, "omitDefault");
    }

    public float? Min { get; }
    public float? Max { get; }
    public (float Min, float Max)? Range { get; }
    public string Tooltip { get; }
    public string Header { get; }
    public bool HideInInspector { get; }

    /// <summary>既定の値のときは、シーンのファイルに書かない。あとから足した項目で、今あるシーンの保存を変えないため。</summary>
    public bool OmitDefault { get; }
    public bool Hdr { get; }
    public bool ShowAlpha { get; }

    /// <summary>文字列の欄を、改行を入れられる複数行にする。</summary>
    public bool Multiline { get; }

    public string Unit { get; }
    public float? Step { get; }

    /// <summary>enum の表示名（型情報の enum の値と同じ順）。空なら enum の名前のまま出す。</summary>
    public IReadOnlyList<string> EnumLabels { get; }

    /// <summary>Inspector のラベル。空ならフィールド名から作る（<c>DisplayNames.Nicify</c>）。</summary>
    public string DisplayName { get; }
}

/// <summary>
/// 条件付き表示（visibleIf、enabledIf）。1 つのフィールドと値の比較と、その and / or だけ。
/// 評価はエディタだけで行う。
/// </summary>
public sealed class FieldCondition
{
    private FieldCondition(
        FieldConditionOperator conditionOperator, string field, JsonNode? value, IReadOnlyList<FieldCondition> children)
    {
        Operator = conditionOperator;
        Field = field;
        Value = value;
        Children = children;
    }

    public FieldConditionOperator Operator { get; }

    /// <summary>比べる相手のフィールド名。And、Or のときは空。</summary>
    public string Field { get; }

    /// <summary>比べる値。In のときは配列。And、Or のときは null。</summary>
    public JsonNode? Value { get; }

    public IReadOnlyList<FieldCondition> Children { get; }

    internal static FieldCondition Parse(JsonNode node)
    {
        var json = node.AsObject();
        var conditionOperator = SchemaJson.RequiredString(json, "op") switch
        {
            "==" => FieldConditionOperator.Equal,
            "!=" => FieldConditionOperator.NotEqual,
            "in" => FieldConditionOperator.In,
            "and" => FieldConditionOperator.And,
            "or" => FieldConditionOperator.Or,
            var unknown => throw new InvalidDataException($"知らない条件の演算子: {unknown}"),
        };

        if (conditionOperator is FieldConditionOperator.And or FieldConditionOperator.Or)
        {
            var children = SchemaJson.RequiredArray(json, "children")
                .Select(child => Parse(child ?? throw new InvalidDataException("条件の children に null がある")))
                .ToList();
            return new FieldCondition(conditionOperator, string.Empty, null, children);
        }

        var value = json["value"]?.DeepClone();
        if (conditionOperator == FieldConditionOperator.In && value is not JsonArray)
        {
            throw new InvalidDataException("in の value は配列でなければならない");
        }
        return new FieldCondition(conditionOperator, SchemaJson.RequiredString(json, "field"), value, []);
    }

    /// <summary>getValue は、フィールド名から今の値を引く。</summary>
    public bool Evaluate(Func<string, JsonNode?> getValue)
    {
        switch (Operator)
        {
            case FieldConditionOperator.Equal:
                return SchemaJson.ValuesEqual(getValue(Field), Value);
            case FieldConditionOperator.NotEqual:
                return !SchemaJson.ValuesEqual(getValue(Field), Value);
            case FieldConditionOperator.In:
                var current = getValue(Field);
                return Value!.AsArray().Any(candidate => SchemaJson.ValuesEqual(current, candidate));
            case FieldConditionOperator.And:
                return Children.All(child => child.Evaluate(getValue));
            case FieldConditionOperator.Or:
                return Children.Any(child => child.Evaluate(getValue));
            default:
                throw new InvalidOperationException($"知らない演算子: {Operator}");
        }
    }
}

public sealed class FieldSchema
{
    internal FieldSchema(JsonObject json)
    {
        Name = SchemaJson.RequiredString(json, "name");
        FieldType = SchemaJson.RequiredString(json, "ftype");
        EnumName = json["enum"]?.GetValue<string>();
        StructName = json["struct"]?.GetValue<string>();
        DefaultValue = json["default"]?.DeepClone();
        Meta = new FieldMetaSchema(json["meta"] as JsonObject);
        if (json["element"] is JsonObject element)
        {
            Element = new FieldSchema(element);
        }
        if (json["ref"] is JsonObject reference)
        {
            var kind = SchemaJson.RequiredString(reference, "kind") switch
            {
                "asset" => ReferenceKind.Asset,
                "entity" => ReferenceKind.Entity,
                var unknown => throw new InvalidDataException($"知らない参照の種類: {unknown}"),
            };
            var required = (reference["requires"] ?? reference["requiredComponents"]) is JsonArray components
                ? components.Select(component => component!.GetValue<string>()).ToList()
                : [];
            Reference = new ReferenceSchema(kind, SchemaJson.OptionalString(reference, "assetType"), required);
        }
        if (json["visibleIf"] is { } visibleIf)
        {
            VisibleIf = FieldCondition.Parse(visibleIf);
        }
        if (json["enabledIf"] is { } enabledIf)
        {
            EnabledIf = FieldCondition.Parse(enabledIf);
        }
    }

    public string Name { get; }

    /// <summary>型情報の ftype（bool、int、float、vec3、enum、ref など）。</summary>
    public string FieldType { get; }

    public string? EnumName { get; }

    /// <summary>ftype が struct のときの、構造体の名前（<see cref="SchemaDocument.FindStruct"/> で引く）。struct でなければ null。</summary>
    public string? StructName { get; }

    /// <summary>ftype が list のときの、要素 1 つ分のフィールド（名前は空）。list でなければ（型情報に無ければ）null。</summary>
    public FieldSchema? Element { get; }

    public ReferenceSchema? Reference { get; }

    /// <summary>C++ のフィールドの初期値から作った既定値。使う側は DeepClone してから持つ。</summary>
    public JsonNode? DefaultValue { get; }

    public FieldMetaSchema Meta { get; }
    public FieldCondition? VisibleIf { get; }
    public FieldCondition? EnabledIf { get; }
}

public sealed class ComponentSchema
{
    private readonly Dictionary<string, FieldSchema> _fieldsByName;

    internal ComponentSchema(JsonObject json)
    {
        TypeName = SchemaJson.RequiredString(json, "type");
        Category = SchemaJson.OptionalString(json, "category");
        ClassId = json["classId"]?.GetValue<int>() ?? 114;
        SerializedVersion = json["serializedVersion"]?.GetValue<int>() ?? 1;
        FormerNames = json["formerNames"] is JsonArray names
            ? names.Select(name => name!.GetValue<string>()).ToList()
            : [];
        Fields = SchemaJson.RequiredArray(json, "fields")
            .Select(field => new FieldSchema(field?.AsObject() ?? throw new InvalidDataException("fields に null がある")))
            .ToList();
        _fieldsByName = Fields.ToDictionary(field => field.Name);
    }

    /// <summary>構造体の中の値を、部品の項目と同じ欄で編集するための型情報。ファイルには書かない。</summary>
    internal ComponentSchema(string typeName, StructSchema info)
    {
        TypeName = typeName;
        Category = string.Empty;
        FormerNames = [];
        Fields = info.Fields;
        _fieldsByName = Fields.ToDictionary(field => field.Name);
    }

    public string TypeName { get; }
    public string Category { get; }

    /// <summary>YAML のクラス ID。シーンのファイルを書くときに使う。</summary>
    public int ClassId { get; }

    /// <summary>現行の版。シーンのファイルの serializedVersion に書く。</summary>
    public int SerializedVersion { get; }

    public IReadOnlyList<string> FormerNames { get; }
    public IReadOnlyList<FieldSchema> Fields { get; }

    public FieldSchema? FindField(string name)
    {
        return _fieldsByName.GetValueOrDefault(name);
    }
}

public sealed record EnumValueSchema(string Name, int Value);

public sealed record EnumSchema(string Name, IReadOnlyList<EnumValueSchema> Values);

/// <summary>構造体の型情報。<see cref="Fields"/> の順は、ファイルの順（照合の値と YAML が、この順で並べる）。</summary>
public sealed record StructSchema(string Name, IReadOnlyList<FieldSchema> Fields);

/// <summary>
/// schema.json（型情報）。エディタはランタイムが止まっていても、このファイルで編集を続ける。
/// schemaHash はファイルに書かれた値を読むだけで、C# では計算しない。
/// </summary>
public sealed class SchemaDocument
{
    private readonly Dictionary<string, ComponentSchema> _componentsByName;
    private readonly Dictionary<string, ComponentSchema> _volumeOverridesByName;
    private readonly Dictionary<string, EnumSchema> _enumsByName;
    private readonly Dictionary<string, StructSchema> _structsByName;
    private readonly HashSet<string> _scriptTypes;

    private SchemaDocument(
        string schemaHash,
        IReadOnlyList<ComponentSchema> components,
        IReadOnlyList<ComponentSchema> volumeOverrides,
        IReadOnlyList<EnumSchema> enums,
        IReadOnlyList<StructSchema> structs,
        IEnumerable<string>? scriptTypes = null)
    {
        _scriptTypes = [.. scriptTypes ?? []];
        SchemaHash = schemaHash;
        Components = components;
        VolumeOverrides = volumeOverrides;
        Enums = enums;
        _componentsByName = components.ToDictionary(component => component.TypeName);
        _volumeOverridesByName = volumeOverrides.ToDictionary(info => info.TypeName);
        _enumsByName = enums.ToDictionary(info => info.Name);
        Structs = structs;
        _structsByName = structs.ToDictionary(info => info.Name);
    }

    public string SchemaHash { get; }
    public IReadOnlyList<ComponentSchema> Components { get; }

    /// <summary>Volume のオーバーライドの型情報。Components には含めない（Add Component に混ぜないため）。</summary>
    public IReadOnlyList<ComponentSchema> VolumeOverrides { get; }

    public IReadOnlyList<EnumSchema> Enums { get; }

    /// <summary>コンポーネントとメッセージが使う構造体の型情報。</summary>
    public IReadOnlyList<StructSchema> Structs { get; }

    /// <exception cref="System.Text.Json.JsonException">JSON として読めないとき。</exception>
    /// <exception cref="InvalidDataException">schema.json の形になっていないとき。</exception>
    public static SchemaDocument Parse(string json)
    {
        var root = JsonNode.Parse(json) as JsonObject
            ?? throw new InvalidDataException("schema.json の最上位はオブジェクトでなければならない");

        var components = SchemaJson.RequiredArray(root, "components")
            .Select(component => new ComponentSchema(component?.AsObject() ?? throw new InvalidDataException("components に null がある")))
            .ToList();
        // volumeOverrides の節が無い schema.json（古いもの、テストの見本）は、オーバーライドが無いものとして読む。
        var volumeOverrides = (root["volumeOverrides"] as JsonArray ?? [])
            .Select(info => new ComponentSchema(info?.AsObject() ?? throw new InvalidDataException("volumeOverrides に null がある")))
            .ToList();
        var enums = SchemaJson.RequiredArray(root, "enums")
            .Select(ParseEnum)
            .ToList();
        // structs の節が無い schema.json（古いもの、スクリプトの型のもの）は、構造体が無いものとして読む。
        var structs = (root["structs"] as JsonArray ?? [])
            .Select(ParseStruct)
            .ToList();
        return new SchemaDocument(SchemaJson.RequiredString(root, "schemaHash"), components, volumeOverrides, enums, structs);
    }

    /// <summary>プロジェクトの中の、スクリプトの型の schema.json の場所。</summary>
    public static string ProjectSchemaPath(string projectDir)
        => Path.Combine(projectDir, "Library", "ScriptAssemblies", "schema.json");

    /// <summary>
    /// エディタの schema.json に、プロジェクトのスクリプトの型の schema.json を合わせて読む。
    /// プロジェクトが無いか、そのファイルがまだ無いときは、エディタの分だけ。
    /// </summary>
    /// <exception cref="System.Text.Json.JsonException">どちらかが JSON として読めないとき。</exception>
    /// <exception cref="InvalidDataException">どちらかが schema.json の形になっていないとき。</exception>
    public static SchemaDocument Load(string builtinPath, string? projectDir)
    {
        var builtin = Parse(File.ReadAllText(builtinPath));
        var projectPath = projectDir is null ? null : ProjectSchemaPath(projectDir);
        return File.Exists(projectPath) ? builtin.MergedWith(Parse(File.ReadAllText(projectPath))) : builtin;
    }

    /// <summary>
    /// この型情報に、プロジェクトの型情報を足したもの。
    /// 名前が重なった型は、こちらの定義を残す（スクリプトが、組み込みの型の意味を変えないようにするため）。
    /// schemaHash は、こちらの値のまま（ランタイムとの照合は、エディタの schema.json のハッシュで行う）。
    /// </summary>
    public SchemaDocument MergedWith(SchemaDocument project)
    {
        var added = project.Components.Where(component => !_componentsByName.ContainsKey(component.TypeName)).ToList();
        return new SchemaDocument(
            SchemaHash,
            [.. Components, .. added],
            [.. VolumeOverrides, .. project.VolumeOverrides.Where(info => !_volumeOverridesByName.ContainsKey(info.TypeName))],
            [.. Enums, .. project.Enums.Where(info => !_enumsByName.ContainsKey(info.Name))],
            [.. Structs, .. project.Structs.Where(info => !_structsByName.ContainsKey(info.Name))],
            [.. _scriptTypes, .. added.Select(component => component.TypeName)]);
    }

    /// <summary>
    /// プロジェクトのスクリプトが足したコンポーネントの型か（<see cref="MergedWith"/> で足した型）。
    /// シーンのファイルは、この型だけを <c>.h</c> の GUID で指す。
    /// </summary>
    public bool IsScript(string typeName)
    {
        return _scriptTypes.Contains(typeName);
    }

    public ComponentSchema? FindComponent(string typeName)
    {
        return _componentsByName.GetValueOrDefault(typeName);
    }

    public ComponentSchema? FindVolumeOverride(string typeName)
    {
        return _volumeOverridesByName.GetValueOrDefault(typeName);
    }

    public EnumSchema? FindEnum(string name)
    {
        return _enumsByName.GetValueOrDefault(name);
    }

    public StructSchema? FindStruct(string name)
    {
        return _structsByName.GetValueOrDefault(name);
    }

    private static StructSchema ParseStruct(JsonNode? node)
    {
        var json = node?.AsObject() ?? throw new InvalidDataException("structs に null がある");
        var fields = SchemaJson.RequiredArray(json, "fields")
            .Select(field => new FieldSchema(field?.AsObject() ?? throw new InvalidDataException("structs の fields に null がある")))
            .ToList();
        return new StructSchema(SchemaJson.RequiredString(json, "name"), fields);
    }

    private static EnumSchema ParseEnum(JsonNode? node)
    {
        var json = node?.AsObject() ?? throw new InvalidDataException("enums に null がある");
        var values = SchemaJson.RequiredArray(json, "values")
            .Select(value => new EnumValueSchema(
                SchemaJson.RequiredString(value!.AsObject(), "name"), value["value"]!.GetValue<int>()))
            .ToList();
        return new EnumSchema(SchemaJson.RequiredString(json, "name"), values);
    }
}

/// <summary>schema.json を読む小さな補助。足りない項目は InvalidDataException にする。</summary>
internal static class SchemaJson
{
    public static string RequiredString(JsonObject json, string key)
    {
        return json[key] is JsonValue value && value.TryGetValue<string>(out var text)
            ? text
            : throw new InvalidDataException($"文字列の項目 \"{key}\" が無い");
    }

    public static JsonArray RequiredArray(JsonObject json, string key)
    {
        return json[key] as JsonArray ?? throw new InvalidDataException($"配列の項目 \"{key}\" が無い");
    }

    public static string OptionalString(JsonObject? json, string key)
    {
        return json?[key]?.GetValue<string>() ?? string.Empty;
    }

    public static bool OptionalBool(JsonObject? json, string key)
    {
        return json?[key]?.GetValue<bool>() ?? false;
    }

    public static float? OptionalFloat(JsonObject? json, string key)
    {
        var value = json?[key];
        return value is null ? null : (float)value.GetValue<double>();
    }

    /// <summary>
    /// JSON の値の比べ方。数は double として、文字列と真偽値はそのまま比べる。
    /// 1 と 1.0 は同じ値として扱う（C++ が書く数の形は、型によって変わるため）。
    /// </summary>
    public static bool ValuesEqual(JsonNode? left, JsonNode? right)
    {
        if (left is null || right is null)
        {
            return left is null && right is null;
        }
        // 数は、持っている型（double、float、int、long）によらず、数として比べる。
        if (Data.SchemaValueCheck.TryGetNumber(left, out var leftNumber))
        {
            return Data.SchemaValueCheck.TryGetNumber(right, out var rightNumber) && leftNumber == rightNumber;
        }
        if (left is JsonValue leftValue && right is JsonValue rightValue)
        {
            if (leftValue.TryGetValue<string>(out var leftText))
            {
                return rightValue.TryGetValue<string>(out var rightText) && leftText == rightText;
            }
            if (leftValue.TryGetValue<bool>(out var leftFlag))
            {
                return rightValue.TryGetValue<bool>(out var rightFlag) && leftFlag == rightFlag;
            }
        }
        return JsonNode.DeepEquals(left, right);
    }
}

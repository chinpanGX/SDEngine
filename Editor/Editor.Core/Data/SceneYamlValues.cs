using System.Globalization;
using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Data;

/// <summary>
/// 曲線、色の変化、構造体の、コンポーネントの YAML の読み書き。どれも 1 行の <c>{...}</c> で書く（C++ の ComponentYamlValues と同じ形）。
/// 読む側は、知らない項目と断る値で <see cref="InvalidDataException"/> を投げる（数として読めないときは FormatException か OverflowException）。
/// 呼ぶ側が、この 3 つを捕まえる。
/// </summary>
internal static class SceneYamlValues
{
    private static readonly string[] CurveKeyNames = ["time", "value", "inSlope", "outSlope"];
    private static readonly string[] ColorNames = ["r", "g", "b", "a"];

    // Unity の AnimationCurve の、前後の繰り返しの既定（Clamp）。
    private const int DefaultInfinity = 2;
    private const int TicksMax = 65535;

    // 色の変化の辞書の項目の数。key、ctime、atime が 8 個ずつと、m_Mode、点の数が 2 つ。
    private const int GradientEntryCount = GradientData.MaxKeys * 3 + 3;

    /// <exception cref="InvalidDataException">曲線の形でない。</exception>
    public static string FormatCurve(JsonNode? value)
    {
        if (value is not JsonObject curve || curve["keys"] is not JsonArray keys)
        {
            throw new InvalidDataException("曲線の形でない");
        }
        var builder = new StringBuilder("{m_Curve: [");
        for (var index = 0; index < keys.Count; index++)
        {
            var key = keys[index] as JsonObject ?? throw new InvalidDataException("曲線の点がオブジェクトでない");
            builder.Append(index == 0 ? "{" : ", {")
                .AppendJoin(", ", CurveKeyNames.Select(name => $"{name}: {Float(key[name], name)}"))
                .Append('}');
        }
        return builder.Append("], m_PreInfinity: ").Append(Integer(curve["preInfinity"], "preInfinity"))
            .Append(", m_PostInfinity: ").Append(Integer(curve["postInfinity"], "postInfinity")).Append('}').ToString();
    }

    /// <summary>無い m_Curve は点なし、無い m_PreInfinity と m_PostInfinity は 2 として読む。</summary>
    public static JsonNode ParseCurve(YamlNode node)
    {
        if (node.Kind != YamlNodeKind.Map)
        {
            throw new InvalidDataException("曲線が {m_Curve, m_PreInfinity, m_PostInfinity} の形でない");
        }
        var keys = new JsonArray();
        var (pre, post) = (DefaultInfinity, DefaultInfinity);
        foreach (var (name, child) in node.Entries)
        {
            switch (name)
            {
                case "m_Curve":
                    if (child.Kind != YamlNodeKind.Seq)
                    {
                        throw new InvalidDataException("m_Curve が並びでない");
                    }
                    foreach (var item in child.Items)
                    {
                        var values = JsonVectors.Read(SceneYaml.ParseFloats(item, CurveKeyNames), 4, new float[4]);
                        var key = new JsonObject();
                        for (var index = 0; index < CurveKeyNames.Length; index++)
                        {
                            key[CurveKeyNames[index]] = (double)values[index];
                        }
                        keys.Add(key);
                    }
                    break;
                case "m_PreInfinity":
                    pre = ScalarInt(child, name);
                    break;
                case "m_PostInfinity":
                    post = ScalarInt(child, name);
                    break;
                default:
                    throw new InvalidDataException($"曲線に知らない項目がある: {name}");
            }
        }
        return new JsonObject { ["keys"] = keys, ["preInfinity"] = pre, ["postInfinity"] = post };
    }

    /// <summary>使わない点も 0 で書き、いつも 27 個の項目を書く。不透明度の点の値は、同じ番号の key の a に書く。</summary>
    /// <exception cref="InvalidDataException">色の変化の形でない、または断る値がある。</exception>
    public static string FormatGradient(JsonNode? value)
    {
        var gradient = GradientData.FromJson(value);
        var builder = new StringBuilder("{");
        for (var index = 0; index < GradientData.MaxKeys; index++)
        {
            var color = index < gradient.ColorKeys.Count ? gradient.ColorKeys[index] : default;
            var alpha = index < gradient.AlphaKeys.Count ? gradient.AlphaKeys[index].Alpha : 0;
            builder.Append(CultureInfo.InvariantCulture,
                $"key{index}: {{r: {Text(color.R)}, g: {Text(color.G)}, b: {Text(color.B)}, a: {Text(alpha)}}}, ");
        }
        for (var index = 0; index < GradientData.MaxKeys; index++)
        {
            var ticks = index < gradient.ColorKeys.Count ? GradientData.TimeToTicks(gradient.ColorKeys[index].Time) : 0;
            builder.Append(CultureInfo.InvariantCulture, $"ctime{index}: {ticks}, ");
        }
        for (var index = 0; index < GradientData.MaxKeys; index++)
        {
            var ticks = index < gradient.AlphaKeys.Count ? GradientData.TimeToTicks(gradient.AlphaKeys[index].Time) : 0;
            builder.Append(CultureInfo.InvariantCulture, $"atime{index}: {ticks}, ");
        }
        return builder.Append(CultureInfo.InvariantCulture,
            $"m_Mode: {(int)gradient.Mode}, m_NumColorKeys: {gradient.ColorKeys.Count}, m_NumAlphaKeys: {gradient.AlphaKeys.Count}}}").ToString();
    }

    /// <summary>点の数より後ろの値は、使わない。直して読むことはしない。</summary>
    public static JsonNode ParseGradient(YamlNode node)
    {
        // 項目の数が合い、下で読む 27 個が全部あれば、知らない項目は無い。
        if (node.Kind != YamlNodeKind.Map || node.Entries.Count != GradientEntryCount)
        {
            throw new InvalidDataException($"色の変化の項目が {GradientEntryCount} 個でない");
        }
        var mode = ChildInt(node, "m_Mode");
        var colorCount = ChildInt(node, "m_NumColorKeys");
        var alphaCount = ChildInt(node, "m_NumAlphaKeys");
        if (!Enum.IsDefined((GradientMode)mode))
        {
            throw new InvalidDataException($"m_Mode に無い値: {mode}");
        }
        if (colorCount is < 0 or > GradientData.MaxKeys || alphaCount is < 0 or > GradientData.MaxKeys)
        {
            throw new InvalidDataException($"点の数が 0〜{GradientData.MaxKeys} でない");
        }
        var colorKeys = new List<GradientColorKey>();
        var alphaKeys = new List<GradientAlphaKey>();
        for (var index = 0; index < GradientData.MaxKeys; index++)
        {
            var key = node.Get($"key{index}") ?? throw new InvalidDataException($"key{index} が無い");
            var rgba = JsonVectors.Read(SceneYaml.ParseFloats(key, ColorNames), 4, new float[4]);
            var colorTicks = Ticks(node, $"ctime{index}");
            var alphaTicks = Ticks(node, $"atime{index}");
            if (index < colorCount)
            {
                colorKeys.Add(new(GradientData.TimeFromTicks(colorTicks), rgba[0], rgba[1], rgba[2]));
            }
            if (index < alphaCount)
            {
                alphaKeys.Add(new(GradientData.TimeFromTicks(alphaTicks), rgba[3]));
            }
        }
        // 時間の逆順の検査は、JSON の側の 1 か所に置いてある。
        var json = new GradientData(colorKeys, alphaKeys, (GradientMode)mode).ToJson();
        _ = GradientData.FromJson(json);
        return json;
    }

    /// <summary>項目は、型情報の名前のまま、型情報の順に書く。JSON は、全部の項目を持つこと。</summary>
    /// <exception cref="SceneYamlException">構造体の形でない、または項目の値が書けない。</exception>
    public static string FormatStruct(SchemaDocument schema, string typeName, FieldSchema field, JsonNode? value)
    {
        var info = FindStruct(schema, field, message => new SceneYamlException($"{typeName}.{field.Name}: {message}"));
        if (value is not JsonObject members)
        {
            throw new SceneYamlException($"{typeName}.{field.Name}: 構造体がオブジェクトでない");
        }
        if (members.Select(member => member.Key).FirstOrDefault(name => info.Fields.All(candidate => candidate.Name != name)) is { } unknown)
        {
            throw new SceneYamlException($"{typeName}.{field.Name}: 知らない項目がある: {unknown}");
        }
        return "{" + string.Join(", ", info.Fields.Select(member => members.ContainsKey(member.Name)
            ? $"{member.Name}: {SceneYaml.FormatValue(schema, $"{typeName}.{field.Name}", member, members[member.Name])}"
            : throw new SceneYamlException($"{typeName}.{field.Name}: 項目が無い: {member.Name}"))) + "}";
    }

    /// <summary>無い項目は、構造体の既定値にする。コンポーネントの項目の既定値は使わない（並びの要素には、それが無いため）。</summary>
    public static JsonNode ParseStruct(SchemaDocument schema, FieldSchema field, YamlNode node, Dictionary<long, EntityId> guids)
    {
        var info = FindStruct(schema, field, message => new InvalidDataException(message));
        if (node.Kind != YamlNodeKind.Map)
        {
            throw new InvalidDataException("構造体が {...} の形でない");
        }
        var members = new JsonObject();
        foreach (var (name, child) in node.Entries)
        {
            var member = info.Fields.FirstOrDefault(candidate => candidate.Name == name)
                ?? throw new InvalidDataException($"{info.Name} に知らない項目がある: {name}");
            members[name] = SceneYaml.ParseValue(schema, member, child, guids);
        }
        var result = new JsonObject();
        foreach (var member in info.Fields)
        {
            result[member.Name] = members.ContainsKey(member.Name) ? members[member.Name]?.DeepClone() : member.DefaultValue?.DeepClone();
        }
        return result;
    }

    private static StructSchema FindStruct(SchemaDocument schema, FieldSchema field, Func<string, Exception> error)
    {
        return (field.StructName is null ? null : schema.FindStruct(field.StructName))
            ?? throw error($"構造体が型情報に無い: {field.StructName}");
    }

    private static string Float(JsonNode? node, string name)
    {
        return SchemaValueCheck.TryGetNumber(node, out var number) && double.IsFinite(number)
            ? Text(number)
            : throw new InvalidDataException($"{name} が数でない");
    }

    private static string Text(double value)
    {
        return FloatText.Shortest((float)value);
    }

    private static string Integer(JsonNode? node, string name)
    {
        return SchemaValueCheck.TryGetNumber(node, out var number) && number == Math.Floor(number) && Math.Abs(number) <= int.MaxValue
            ? ((int)number).ToString(CultureInfo.InvariantCulture)
            : throw new InvalidDataException($"{name} が整数でない");
    }

    private static int ScalarInt(YamlNode node, string name)
    {
        return node.Kind == YamlNodeKind.Scalar
            ? int.Parse(node.Text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture)
            : throw new InvalidDataException($"{name} が 1 つの値でない");
    }

    private static int ChildInt(YamlNode node, string name)
    {
        return ScalarInt(node.Get(name) ?? throw new InvalidDataException($"{name} が無い"), name);
    }

    private static int Ticks(YamlNode node, string name)
    {
        var ticks = ChildInt(node, name);
        return ticks is >= 0 and <= TicksMax ? ticks : throw new InvalidDataException($"{name} が 0〜{TicksMax} でない: {ticks}");
    }
}

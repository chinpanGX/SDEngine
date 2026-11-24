using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Volume のパラメータの値（型情報の ftype ごとの JSON の形）を、検証して正規の形にする。
/// float はランタイムと同じ 32 bit の値に丸める（読み戻した値と、メモリ上の値を完全に一致させるため。D-TST-04）。
/// </summary>
internal static class VolumeParameterValues
{
    /// <summary>Curve の前後の繰り返しの方式の既定（Unity の Clamp）。C++ の Curve と同じ。</summary>
    public const int DefaultInfinity = 2;

    private static readonly string[] KeyFields = ["time", "value", "inSlope", "outSlope"];

    /// <summary>正規の形の複製を返す。形が違うときは <see cref="ArgumentException"/>。</summary>
    public static JsonNode? Normalize(SchemaDocument schema, FieldSchema field, JsonNode? value)
    {
        JsonNode? Fail(string reason)
        {
            throw new ArgumentException($"{field.Name}: {reason}");
        }

        switch (field.FieldType)
        {
            case "float":
                return RoundedNumber(value) ?? Fail("数でない");
            case "bool":
                return value is JsonValue flag && flag.TryGetValue<bool>(out var on) ? JsonValue.Create(on) : Fail("bool でない");
            case "vec2":
                return RoundedArray(value, 2) ?? Fail("数 2 つの配列でない");
            case "vec4":
                return RoundedArray(value, 4) ?? Fail("数 4 つの配列でない");
            case "color":
                return RoundedArray(value, 4) ?? Fail("数 4 つの配列でない");
            case "enum":
                var info = field.EnumName is null ? null : schema.FindEnum(field.EnumName);
                return value is JsonValue name && name.TryGetValue<string>(out var text) && info?.Values.Any(entry => entry.Name == text) == true
                    ? JsonValue.Create(text)
                    : Fail("enum の名前が型情報に無い");
            case "ref":
                return TryNormalizeReference(value, out var reference) ? reference : Fail("参照の形が違う（null、パスの文字列、{guid, fileID}）");
            case "curve":
                return NormalizeCurve(value) ?? Fail("カーブの形が違う（{keys, preInfinity, postInfinity}）");
            default:
                return Fail($"Volume のパラメータにできない型: {field.FieldType}");
        }
    }

    /// <summary>参照は null（無参照）か、パスの文字列（GUID が使えるまで。D-VOL-11）か、<c>{guid, fileID}</c>。形が違えば偽。</summary>
    private static bool TryNormalizeReference(JsonNode? value, out JsonNode? normalized)
    {
        normalized = null;
        switch (value)
        {
            case null:
                return true;
            case JsonValue text when text.TryGetValue<string>(out var path):
                normalized = JsonValue.Create(path);
                return true;
            case JsonObject reference:
                if (reference["guid"] is not JsonValue guid || !guid.TryGetValue<string>(out var guidText)
                    || !EntityId.TryParse(guidText, out _) || !TryGetFileId(reference["fileID"], out var fileId))
                {
                    return false;
                }
                normalized = new JsonObject { ["guid"] = guidText, ["fileID"] = fileId };
                return true;
            default:
                return false;
        }
    }

    // fileID は符号付き 64 bit 整数（D-CNV-09）。double を通すと 2^53 を超える値が丸められるので、long のまま読む。
    private static bool TryGetFileId(JsonNode? node, out long fileId)
    {
        fileId = 0;
        if (node is JsonValue value && value.TryGetValue<long>(out var exact))
        {
            fileId = exact;
            return true;
        }
        if (!SchemaValueCheck.TryGetNumber(node, out var number) || !double.IsFinite(number) || number != Math.Floor(number)
            || number < long.MinValue || number >= long.MaxValue)
        {
            return false;
        }
        fileId = (long)number;
        return true;
    }

    private static JsonNode? NormalizeCurve(JsonNode? value)
    {
        if (value is not JsonObject curve || curve["keys"] is not JsonArray keys)
        {
            return null;
        }
        var normalizedKeys = new JsonArray();
        foreach (var key in keys)
        {
            if (key is not JsonObject fields)
            {
                return null;
            }
            var normalized = new JsonObject();
            foreach (var name in KeyFields)
            {
                if (RoundedNumber(fields[name]) is not { } number)
                {
                    return null;
                }
                normalized[name] = number;
            }
            normalizedKeys.Add(normalized);
        }
        var result = new JsonObject { ["keys"] = normalizedKeys };
        foreach (var name in new[] { "preInfinity", "postInfinity" })
        {
            var node = curve[name];
            if (node is null)
            {
                result[name] = DefaultInfinity;
            }
            else if (SchemaValueCheck.TryGetNumber(node, out var number) && number == Math.Floor(number))
            {
                result[name] = (long)number;
            }
            else
            {
                return null;
            }
        }
        return result;
    }

    private static JsonValue? RoundedNumber(JsonNode? value)
    {
        return SchemaValueCheck.TryGetNumber(value, out var number) && double.IsFinite(number) && Math.Abs(number) < float.MaxValue
            ? JsonValue.Create((double)(float)number)
            : null;
    }

    private static JsonArray? RoundedArray(JsonNode? value, int count)
    {
        if (value is not JsonArray array || array.Count != count)
        {
            return null;
        }
        var result = new JsonArray();
        foreach (var item in array)
        {
            if (RoundedNumber(item) is not { } number)
            {
                return null;
            }
            result.Add(number);
        }
        return result;
    }
}

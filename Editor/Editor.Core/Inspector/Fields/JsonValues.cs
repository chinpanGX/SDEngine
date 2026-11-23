using System.Text.Json.Nodes;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// コンポーネントの値（JsonNode）の読み書きの補助。ファイルや型情報から読んだ数は JsonElement 由来、
/// エディタが書く数は float か int なので、どちらも読めるようにする。数は float として書く（有効桁を増やさないため）。
/// </summary>
internal static class JsonValues
{
    public static bool TryGetFloat(JsonNode? node, out float value)
    {
        if (node is JsonValue json)
        {
            if (json.TryGetValue<float>(out value))
            {
                return true;
            }
            if (json.TryGetValue<double>(out var number))
            {
                value = (float)number;
                return true;
            }
            if (json.TryGetValue<int>(out var integer))
            {
                value = integer;
                return true;
            }
            if (json.TryGetValue<long>(out var wide))
            {
                value = wide;
                return true;
            }
        }
        value = 0;
        return false;
    }

    public static float GetFloat(JsonNode? node, float fallback = 0)
    {
        return TryGetFloat(node, out var value) ? value : fallback;
    }

    public static int GetInt(JsonNode? node, int fallback = 0)
    {
        if (node is JsonValue json && json.TryGetValue<int>(out var integer))
        {
            return integer;
        }
        return TryGetFloat(node, out var value) ? (int)MathF.Round(value) : fallback;
    }

    public static bool GetBool(JsonNode? node)
    {
        return node is JsonValue json && json.TryGetValue<bool>(out var flag) && flag;
    }

    public static string GetString(JsonNode? node)
    {
        return node is JsonValue json && json.TryGetValue<string>(out var text) ? text : string.Empty;
    }

    /// <summary>配列を count 個の float にする。足りない要素は fallback から埋め、配列でなければ fallback そのもの。</summary>
    public static float[] GetFloats(JsonNode? node, float[] fallback)
    {
        var result = (float[])fallback.Clone();
        if (node is JsonArray array)
        {
            for (var index = 0; index < result.Length && index < array.Count; ++index)
            {
                result[index] = GetFloat(array[index], result[index]);
            }
        }
        return result;
    }

    public static JsonArray ToArray(IReadOnlyList<float> values)
    {
        var array = new JsonArray();
        foreach (var value in values)
        {
            array.Add(JsonValue.Create(value));
        }
        return array;
    }
}

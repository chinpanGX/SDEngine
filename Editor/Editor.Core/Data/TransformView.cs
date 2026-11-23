using System.Numerics;
using System.Text.Json.Nodes;

namespace SDEngine.Editor.Core.Data;

/// <summary>
/// Transform の手書きの型付きの窓口（D-ECS-08、20_ECS §3.3）。中身は ComponentData を読み書きする。
/// 値の変更で通知を出すのは SceneDocument の API だけなので、編集は SceneDocument.SetFields を通す。
/// </summary>
public sealed class TransformView
{
    public const string TypeName = "Transform";

    private readonly ComponentData _data;

    public TransformView(ComponentData data)
    {
        if (data.TypeName != TypeName)
        {
            throw new ArgumentException($"{TypeName} でないコンポーネント: {data.TypeName}", nameof(data));
        }
        _data = data;
    }

    public Vector3 LocalPosition
    {
        get
        {
            var values = JsonVectors.Read(_data.Get("localPosition"), 3, [0, 0, 0]);
            return new Vector3(values[0], values[1], values[2]);
        }
        set => _data.Set("localPosition", JsonVectors.Write(value.X, value.Y, value.Z));
    }

    public Quaternion LocalRotation
    {
        get
        {
            var values = JsonVectors.Read(_data.Get("localRotation"), 4, [0, 0, 0, 1]);
            return new Quaternion(values[0], values[1], values[2], values[3]);
        }
        set => _data.Set("localRotation", JsonVectors.Write(value.X, value.Y, value.Z, value.W));
    }

    public Vector3 LocalScale
    {
        get
        {
            var values = JsonVectors.Read(_data.Get("localScale"), 3, [1, 1, 1]);
            return new Vector3(values[0], values[1], values[2]);
        }
        set => _data.Set("localScale", JsonVectors.Write(value.X, value.Y, value.Z));
    }
}

/// <summary>数の配列（ベクトル、クォータニオン）と JsonNode の変換。</summary>
internal static class JsonVectors
{
    /// <summary>形が違う、または無いときは fallback。</summary>
    public static float[] Read(JsonNode? node, int count, float[] fallback)
    {
        if (node is not JsonArray array || array.Count != count)
        {
            return fallback;
        }
        var values = new float[count];
        for (var index = 0; index < count; index++)
        {
            if (!SchemaValueCheck.TryGetNumber(array[index], out var number))
            {
                return fallback;
            }
            values[index] = (float)number;
        }
        return values;
    }

    public static JsonArray Write(params float[] values)
    {
        var array = new JsonArray();
        foreach (var value in values)
        {
            // 型情報の既定値（JSON を読んだ double）と同じ型にそろえる。
            array.Add(JsonValue.Create((double)value));
        }
        return array;
    }
}

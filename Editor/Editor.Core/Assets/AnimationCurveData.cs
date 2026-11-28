using System.Text.Json.Nodes;

namespace SDEngine.Editor.Core.Assets;

/// <summary>カーブのキー 1 つ（ファイルでは <c>time</c>、<c>value</c>、<c>inSlope</c>、<c>outSlope</c>。D-ENG-62 (8)）。</summary>
public readonly record struct CurveKey(double Time, double Value, double InSlope, double OutSlope);

/// <summary>カーブの前後の繰り返し。ファイルの整数（<c>m_PreInfinity</c>、<c>m_PostInfinity</c>）は 2、4、8（C++ の <c>WrapModeFromInfinity</c> と同じ）。</summary>
public enum CurveWrapMode
{
    Clamp = 2,
    Loop = 4,
    PingPong = 8,
}

/// <summary>
/// Curve パラメータの値（変えられない）。編集は新しい値を作る。Profile の中の形は JsonNode（<c>{keys, preInfinity, postInfinity}</c>）のままで、
/// ここは編集と評価のための型付きの見え方（<see cref="FromJson"/>、<see cref="ToJson"/>）。weighted は持たない。
/// <see cref="Evaluate"/> は C++ の <c>AnimationCurve::Evaluate</c>（FR-PP-04）と同じ式（double で計算する）。
/// </summary>
/// <remarks>record の等しさは <see cref="Keys"/> の参照で比べるので、値の比較は <see cref="ToJson"/> の結果で行う。</remarks>
public sealed record AnimationCurveData(IReadOnlyList<CurveKey> Keys, CurveWrapMode PreWrapMode = CurveWrapMode.Clamp, CurveWrapMode PostWrapMode = CurveWrapMode.Clamp)
{
    /// <summary>Profile の値（<c>{keys, preInfinity, postInfinity}</c>）から作る。形が違う（null など）ときは、キー無しのカーブ。</summary>
    public static AnimationCurveData FromJson(JsonNode? node)
    {
        if (node is not JsonObject curve || curve["keys"] is not JsonArray array)
        {
            return new AnimationCurveData([]);
        }
        var keys = array.OfType<JsonObject>()
            .Select(key => new CurveKey(Number(key["time"]), Number(key["value"]), Number(key["inSlope"]), Number(key["outSlope"])))
            .ToArray();
        return new AnimationCurveData(keys, Wrap(curve["preInfinity"]), Wrap(curve["postInfinity"]));
    }

    /// <summary>Profile に入れる形。</summary>
    public JsonNode ToJson()
    {
        return new JsonObject
        {
            ["keys"] = new JsonArray([.. Keys.Select(key => (JsonNode)new JsonObject
            {
                ["time"] = key.Time,
                ["value"] = key.Value,
                ["inSlope"] = key.InSlope,
                ["outSlope"] = key.OutSlope,
            })]),
            ["preInfinity"] = (int)PreWrapMode,
            ["postInfinity"] = (int)PostWrapMode,
        };
    }

    public double Evaluate(double time)
    {
        if (Keys.Count == 0)
        {
            return 0;
        }
        if (Keys.Count == 1)
        {
            return Keys[0].Value;
        }
        var first = Keys[0].Time;
        var last = Keys[^1].Time;
        if (time < first || time > last)
        {
            var mode = time < first ? PreWrapMode : PostWrapMode;
            if (mode == CurveWrapMode.Clamp)
            {
                return time < first ? Keys[0].Value : Keys[^1].Value;
            }
            time = Wrap(time, first, last, mode);
        }
        var right = 1;
        while (right + 1 < Keys.Count && Keys[right].Time < time)
        {
            right++;
        }
        return Hermite(Keys[right - 1], Keys[right], time);
    }

    private static double Wrap(double time, double first, double last, CurveWrapMode mode)
    {
        var length = last - first;
        if (length <= 0)
        {
            return first;
        }
        var u = time - first;
        if (mode == CurveWrapMode.Loop)
        {
            return first + (u - Math.Floor(u / length) * length);
        }
        var period = length * 2;
        var m = u - Math.Floor(u / period) * period;
        return first + (m <= length ? m : period - m);
    }

    private static double Hermite(CurveKey a, CurveKey b, double time)
    {
        var dt = b.Time - a.Time;
        if (dt <= 0)
        {
            return b.Value;
        }
        if (double.IsInfinity(a.OutSlope) || double.IsInfinity(b.InSlope))
        {
            return time >= b.Time ? b.Value : a.Value;
        }
        var s = (time - a.Time) / dt;
        var s2 = s * s;
        var s3 = s2 * s;
        return ((2 * s3) - (3 * s2) + 1) * a.Value + (s3 - (2 * s2) + s) * a.OutSlope * dt
            + ((-2 * s3) + (3 * s2)) * b.Value + (s3 - s2) * b.InSlope * dt;
    }

    private static double Number(JsonNode? node)
    {
        if (node is not JsonValue value)
        {
            return 0;
        }
        // int で作った値は GetValue<double> で取れないので、文字列を経由する。
        return double.TryParse(value.ToJsonString(), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out var number) ? number : 0;
    }

    // 2、4、8 以外は Clamp（C++ の WrapModeFromInfinity と同じ）。
    private static CurveWrapMode Wrap(JsonNode? node)
    {
        return (int)Number(node) switch
        {
            4 => CurveWrapMode.Loop,
            8 => CurveWrapMode.PingPong,
            _ => CurveWrapMode.Clamp,
        };
    }
}

using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>色の変化の、点の間の混ぜ方。番号は、ファイルの <c>m_Mode</c> と C++ の <c>GradientMode</c> と同じ。</summary>
public enum GradientMode
{
    Blend = 0,

    /// <summary>点の間で混ぜない。点の間は、後ろの点の値になる。</summary>
    Fixed = 1,
}

/// <summary>色の点。色はリニア。</summary>
public readonly record struct GradientColorKey(double Time, double R, double G, double B);

public readonly record struct GradientAlphaKey(double Time, double Alpha);

/// <summary>
/// 色の変化の値（変えられない）。編集は新しい値を作る。コンポーネントの中の形は JsonNode（<c>{mode, colorKeys, alphaKeys}</c>）のままで、
/// ここは編集と評価のための型付きの見え方。点は時間の順。点が無ければ白、不透明。
/// <see cref="Evaluate"/> は C++ の <c>EvaluateGradient</c> と同じ規則（double で計算する）。
/// </summary>
/// <remarks>record の等しさは点の並びの参照で比べるので、値の比較は <see cref="ToJson"/> の結果で行う。</remarks>
public sealed record GradientData(
    IReadOnlyList<GradientColorKey> ColorKeys, IReadOnlyList<GradientAlphaKey> AlphaKeys, GradientMode Mode = GradientMode.Blend)
{
    /// <summary>色の点と不透明度の点の、それぞれの上限。</summary>
    public const int MaxKeys = 8;

    private const double TicksMax = 65535.0;

    /// <summary>
    /// コンポーネントの値から作る。直して読むことはしない。
    /// 断る値: 点が <see cref="MaxKeys"/> より多い。時間が 0〜1 の外か、前の点より小さい。色か不透明度が有限の数でない。
    /// <c>mode</c> が <see cref="GradientMode"/> に無い。項目が無い。同じ時間の点と、点の数 0 は受ける。時間は刻みに丸めない。
    /// </summary>
    /// <exception cref="InvalidDataException">形が違う（null を含む）、または断る値がある。</exception>
    public static GradientData FromJson(JsonNode? node)
    {
        if (node is not JsonObject gradient)
        {
            throw new InvalidDataException("色の変化がオブジェクトでない");
        }
        if (gradient["mode"] is not JsonValue modeValue || !modeValue.TryGetValue<string>(out var modeName)
            || !Enum.TryParse<GradientMode>(modeName, out var mode) || !Enum.IsDefined(mode) || mode.ToString() != modeName)
        {
            throw new InvalidDataException("色の変化の mode が Blend でも Fixed でもない");
        }
        var colorKeys = Keys(gradient, "colorKeys").Select(key =>
        {
            if (key["color"] is not JsonArray color || color.Count != 3)
            {
                throw new InvalidDataException("色の点の color が数 3 つの配列でない");
            }
            return new GradientColorKey(Finite(key["time"], "time"), Finite(color[0], "color"), Finite(color[1], "color"), Finite(color[2], "color"));
        }).ToArray();
        var alphaKeys = Keys(gradient, "alphaKeys")
            .Select(key => new GradientAlphaKey(Finite(key["time"], "time"), Finite(key["alpha"], "alpha")))
            .ToArray();
        CheckTimes(colorKeys.Select(key => key.Time));
        CheckTimes(alphaKeys.Select(key => key.Time));
        return new GradientData(colorKeys, alphaKeys, mode);
    }

    /// <summary>コンポーネントに入れる形。</summary>
    public JsonNode ToJson()
    {
        return new JsonObject
        {
            ["mode"] = Mode.ToString(),
            ["colorKeys"] = new JsonArray([.. ColorKeys.Select(key => (JsonNode)new JsonObject
            {
                ["time"] = key.Time,
                ["color"] = new JsonArray(key.R, key.G, key.B),
            })]),
            ["alphaKeys"] = new JsonArray([.. AlphaKeys.Select(key => (JsonNode)new JsonObject
            {
                ["time"] = key.Time,
                ["alpha"] = key.Alpha,
            })]),
        };
    }

    /// <summary>
    /// リニアの色と不透明度。色と不透明度は、別々に求める。
    /// 進みは、最初の点と最後の点の時間の間に収める。時間が進み以上の最初の点を選ぶ。
    /// 点の時間が進みと同じなら、その点の値。違えば、Blend は前の点と sRGB の値で混ぜ、Fixed はその点の値。
    /// そのため、同じ時間の点が並ぶと、その時間では組の最初の点の値になる（Unity と同じ）。
    /// </summary>
    public (double R, double G, double B, double A) Evaluate(double time)
    {
        (double R, double G, double B, double A) result = (1, 1, 1, 1);
        if (ColorKeys.Count > 0)
        {
            var (index, previous, ratio) = FindSegment(ColorKeys.Select(key => key.Time).ToArray(), time);
            var (from, to) = (ColorKeys[previous], ColorKeys[index]);
            // 混ぜないときは、点の色を変換に通さない。往復の誤差を入れないため。
            result = ratio == 1
                ? (to.R, to.G, to.B, 1)
                : (MixInSrgb(from.R, to.R, ratio), MixInSrgb(from.G, to.G, ratio), MixInSrgb(from.B, to.B, ratio), 1);
        }
        if (AlphaKeys.Count > 0)
        {
            var (index, previous, ratio) = FindSegment(AlphaKeys.Select(key => key.Time).ToArray(), time);
            result.A = AlphaKeys[previous].Alpha + (AlphaKeys[index].Alpha - AlphaKeys[previous].Alpha) * ratio;
        }
        return result;
    }

    /// <summary>0〜1 の時間を、ファイルの 0〜65535 の整数にする。0.5 は、0 から遠い側に丸める。</summary>
    public static int TimeToTicks(double time)
    {
        return (int)Math.Round(Math.Clamp(time, 0, 1) * TicksMax, MidpointRounding.AwayFromZero);
    }

    /// <summary>整数 ÷ 65535 を double で計算し、float に丸めた値。</summary>
    public static double TimeFromTicks(int ticks)
    {
        return (float)(ticks / TicksMax);
    }

    /// <summary><c>TimeFromTicks(TimeToTicks(time))</c>。保存と読み込みの往復で変わらない時間。</summary>
    public static double SnapTime(double time)
    {
        return TimeFromTicks(TimeToTicks(time));
    }

    /// <summary>1 成分の変換（IEC 61966-2-1 の区分の式）。0 より小さい値も 1 より大きい値も、切らない。</summary>
    public static double LinearToSrgb(double value)
    {
        return value <= 0.0031308 ? value * 12.92 : 1.055 * Math.Pow(value, 1 / 2.4) - 0.055;
    }

    public static double SrgbToLinear(double value)
    {
        return value <= 0.04045 ? value / 12.92 : Math.Pow((value + 0.055) / 1.055, 2.4);
    }

    private static double MixInSrgb(double from, double to, double ratio)
    {
        var (a, b) = (LinearToSrgb(from), LinearToSrgb(to));
        return SrgbToLinear(a + (b - a) * ratio);
    }

    // 時間が time 以上の最初の点、混ぜる相手の点、混ぜる割合。割合が 1 のときは、その点の値だけを使う。
    private (int Index, int Previous, double Ratio) FindSegment(double[] times, double time)
    {
        var clamped = Math.Clamp(time, times[0], times[^1]);
        var index = Array.FindIndex(times, candidate => candidate >= clamped);
        if (times[index] == clamped || Mode == GradientMode.Fixed)
        {
            return (index, index, 1);
        }
        // ここでは、前の点の時間 < clamped < 点の時間。最初の点は、収めた時間以上なので、前の点が必ずある。
        return (index, index - 1, (clamped - times[index - 1]) / (times[index] - times[index - 1]));
    }

    private static IEnumerable<JsonObject> Keys(JsonObject gradient, string name)
    {
        if (gradient[name] is not JsonArray array)
        {
            throw new InvalidDataException($"色の変化に {name} の配列が無い");
        }
        if (array.Count > MaxKeys)
        {
            throw new InvalidDataException($"{name} の点が {MaxKeys} 個より多い");
        }
        return array.Select(key => key as JsonObject ?? throw new InvalidDataException($"{name} の点がオブジェクトでない"));
    }

    private static double Finite(JsonNode? node, string name)
    {
        return SchemaValueCheck.TryGetNumber(node, out var number) && double.IsFinite(number)
            ? number
            : throw new InvalidDataException($"色の変化の {name} が有限の数でない");
    }

    private static void CheckTimes(IEnumerable<double> times)
    {
        var previous = 0.0;
        foreach (var time in times)
        {
            if (time < 0 || time > 1 || time < previous)
            {
                throw new InvalidDataException($"色の変化の点の時間が 0〜1 の外か、前の点より小さい: {time}");
            }
            previous = time;
        }
    }
}

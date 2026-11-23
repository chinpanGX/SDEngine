using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Tests;

/// <summary>
/// Volume Profile のテスト用の型情報と見本のファイル（Tests/Data/Volume/）。
/// C++ の VolumeProfileLoaderTests が同じファイルを読むので、変えるときは両方を直す（D-TST-09）。
/// </summary>
internal static class VolumeSamples
{
    public const string All = "TestVolumeAll";
    public const string Second = "TestVolumeSecond";
    public const string Unknown = "UnknownEffect";

    /// <summary>C++ のテストの exe だけが登録する 2 つのオーバーライド（9 種類のパラメータを持つ TestVolumeAll など）の型情報。</summary>
    public static SchemaDocument LoadSchema()
    {
        return SchemaDocument.Parse(ReadData("schema_volume_sample.json"));
    }

    public static string ReadData(string fileName)
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "Volume", fileName));
    }

    /// <summary>エディタが書いた見本のファイル（TestVolumeAll、TestVolumeSecond、型情報に無い UnknownEffect）。</summary>
    public static string SampleText => ReadData("sample.volumeprofile");

    public static JsonNode Curve(params (double Time, double Value, double InSlope, double OutSlope)[] keys)
    {
        return new JsonObject
        {
            ["keys"] = new JsonArray([.. keys.Select(key => (JsonNode)new JsonObject
            {
                ["time"] = key.Time,
                ["value"] = key.Value,
                ["inSlope"] = key.InSlope,
                ["outSlope"] = key.OutSlope,
            })]),
            ["preInfinity"] = 2,
            ["postInfinity"] = 2,
        };
    }

    /// <summary>メモリ上の 2 つの Profile が、コンポーネントの並び、有効チェック、パラメータの override と値まで同じか。違えば理由、同じなら null。</summary>
    public static string? Difference(VolumeProfileDocument expected, VolumeProfileDocument actual)
    {
        if (!expected.Components.Select(component => component.TypeName).SequenceEqual(actual.Components.Select(component => component.TypeName)))
        {
            return "コンポーネントの並びが違う";
        }
        foreach (var (left, right) in expected.Components.Zip(actual.Components))
        {
            if (left.Active != right.Active || left.IsKnown != right.IsKnown)
            {
                return $"{left.TypeName}: 有効チェックか型情報の有無が違う";
            }
            if (!left.Parameters.Keys.Order().SequenceEqual(right.Parameters.Keys.Order()))
            {
                return $"{left.TypeName}: パラメータの名前が違う";
            }
            foreach (var (name, parameter) in left.Parameters)
            {
                var other = right.Parameters[name];
                if (parameter.OverrideState != other.OverrideState || !SameJson(parameter.Value, other.Value))
                {
                    return $"{left.TypeName}.{name}: {parameter.OverrideState} {parameter.Value?.ToJsonString()} と {other.OverrideState} {other.Value?.ToJsonString()}";
                }
            }
        }
        return null;
    }

    /// <summary>JSON の値が同じか。数は、持っている型によらず数として比べる。</summary>
    public static bool SameJson(JsonNode? left, JsonNode? right)
    {
        switch (left, right)
        {
            case (null, null):
                return true;
            case (JsonObject leftObject, JsonObject rightObject):
                return leftObject.Count == rightObject.Count
                    && leftObject.All(entry => rightObject.TryGetPropertyValue(entry.Key, out var other) && SameJson(entry.Value, other));
            case (JsonArray leftArray, JsonArray rightArray):
                return leftArray.Count == rightArray.Count && leftArray.Zip(rightArray).All(pair => SameJson(pair.First, pair.Second));
            case (JsonValue leftValue, JsonValue rightValue):
                if (leftValue.TryGetValue<string>(out var leftText))
                {
                    return rightValue.TryGetValue<string>(out var rightText) && leftText == rightText;
                }
                if (leftValue.TryGetValue<bool>(out var leftFlag))
                {
                    return rightValue.TryGetValue<bool>(out var rightFlag) && leftFlag == rightFlag;
                }
                return Number(leftValue) is { } leftNumber && Number(rightValue) is { } rightNumber && leftNumber == rightNumber;
            default:
                return false;
        }
    }

    private static double? Number(JsonValue value)
    {
        if (value.TryGetValue<double>(out var asDouble))
        {
            return asDouble;
        }
        if (value.TryGetValue<long>(out var asLong))
        {
            return asLong;
        }
        return value.TryGetValue<int>(out var asInt) ? asInt : null;
    }
}

/// <summary>テストごとの一時フォルダ（終わったら消す）。</summary>
internal sealed class VolumeTempFolder : IDisposable
{
    public VolumeTempFolder()
    {
        Path = System.IO.Path.Combine(System.IO.Path.GetTempPath(), "sdengine-volume-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path);
    }

    public string Path { get; }

    public string File(string name)
    {
        return System.IO.Path.Combine(Path, name);
    }

    public void Dispose()
    {
        try
        {
            Directory.Delete(Path, recursive: true);
        }
        catch (IOException)
        {
        }
        catch (UnauthorizedAccessException)
        {
        }
    }
}

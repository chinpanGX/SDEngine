using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

public class AnimationCurveDataTests
{
    [Fact]
    public void Json_round_trip_keeps_keys_and_wrap_modes()
    {
        var json = VolumeSamples.Curve((0, 0, 0, 2), (1, 1, 0.5, 0));
        json["preInfinity"] = 4;
        json["postInfinity"] = 8;

        var data = AnimationCurveData.FromJson(json);

        Assert.Equal(CurveWrapMode.Loop, data.PreWrapMode);
        Assert.Equal(CurveWrapMode.PingPong, data.PostWrapMode);
        Assert.Equal(2, data.Keys.Count);
        Assert.True(JsonNode.DeepEquals(json, data.ToJson()));
    }

    // C++ の AnimationCurveTests も同じファイルを読む（D-TST-09）。
    [Fact]
    public void Evaluate_matches_the_shared_samples_of_the_cpp_side()
    {
        var root = JsonNode.Parse(VolumeSamples.ReadData("curve_samples.json"))!;
        var tolerance = ToleranceOf(root["tolerance"]!.GetValue<string>());
        foreach (var entry in root["curves"]!.AsArray())
        {
            var curve = AnimationCurveData.FromJson(entry);
            foreach (var sample in entry!["samples"]!.AsArray())
            {
                var time = sample!["time"]!.GetValue<double>();
                var expected = sample["value"]!.GetValue<double>();
                Assert.True(Math.Abs(curve.Evaluate(time) - expected) <= tolerance, $"{entry["name"]} t={time}");
            }
        }
    }

    private static double ToleranceOf(string name)
    {
        var root = JsonNode.Parse(RepoFile.Read(Path.Combine("Tests", "tolerances.json")))!;
        return root[name]!["value"]!.GetValue<double>();
    }
}

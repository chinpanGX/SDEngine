using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using Xunit;

namespace SDEngine.Editor.Tests;

public class GradientDataTests
{
    // C++ の GradientTests も同じファイルを読む。
    [Fact]
    public void Evaluate_matches_the_shared_samples()
    {
        var root = JsonNode.Parse(File.ReadAllText(SampleScenes.ParticleDataPath("gradient_samples.json")))!;
        var tolerances = JsonNode.Parse(RepoFile.Read(Path.Combine("Tests", "tolerances.json")))!;
        var tolerance = tolerances[root["tolerance"]!.GetValue<string>()]!["value"]!.GetValue<double>();
        var count = 0;
        foreach (var entry in root["gradients"]!.AsArray())
        {
            var gradient = GradientData.FromJson(entry);
            foreach (var sample in entry!["samples"]!.AsArray())
            {
                var time = sample!["time"]!.GetValue<double>();
                var expected = sample["color"]!.AsArray().Select(value => value!.GetValue<double>()).ToArray();
                var (r, g, b, a) = gradient.Evaluate(time);
                double[] actual = [r, g, b, a];
                for (var index = 0; index < 4; index++)
                {
                    Assert.True(Math.Abs(actual[index] - expected[index]) <= tolerance, $"{entry["name"]} t={time} [{index}]: {actual[index]}");
                }
                count++;
            }
        }
        Assert.True(count > 0);
    }

    [Fact]
    public void Json_round_trip_keeps_the_keys_and_the_mode()
    {
        var json = SampleScenes.GradientJson(GradientMode.Fixed, [(0, 1, 0, 0), (1, 0, 0, 2)], [(0.5, 0.25)]);

        var data = GradientData.FromJson(json);

        Assert.Equal(GradientMode.Fixed, data.Mode);
        Assert.Equal(2, data.ColorKeys.Count);
        Assert.True(JsonNode.DeepEquals(json, data.ToJson()));
    }

    [Fact]
    public void Bad_json_is_refused()
    {
        var schema = SampleScenes.LoadSchema();
        var field = schema.FindComponent(SampleScenes.ParticleValuesType)!.Fields.Single(candidate => candidate.Name == "ramp");
        JsonObject Good() => SampleScenes.GradientJson(GradientMode.Blend, [(0.25, 1, 0, 0), (0.5, 0, 1, 0)], [(0, 1)]).AsObject();
        Assert.Null(SchemaValueCheck.Describe(schema, field, Good()));

        var nine = Good();
        for (var index = 0; index < 7; index++)
        {
            nine["colorKeys"]!.AsArray().Add(new JsonObject { ["time"] = 0.5, ["color"] = new JsonArray(0, 0, 0) });
        }
        var outside = Good();
        outside["colorKeys"]![1]!["time"] = 1.5;
        var backwards = Good();
        backwards["colorKeys"]![1]!["time"] = 0.125;
        var mode = Good();
        mode["mode"] = "Other";
        var missing = Good();
        missing.Remove("alphaKeys");

        foreach (var bad in new JsonNode?[] { nine, outside, backwards, mode, missing, null })
        {
            Assert.Throws<InvalidDataException>(() => GradientData.FromJson(bad));
            Assert.NotNull(SchemaValueCheck.Describe(schema, field, bad));
        }

        // 同じ時間の点と、点の数 8 は受ける。
        var eight = Good();
        for (var index = 0; index < 6; index++)
        {
            eight["colorKeys"]!.AsArray().Add(new JsonObject { ["time"] = GradientData.SnapTime(0.5), ["color"] = new JsonArray(0, 0, 0) });
        }
        Assert.Equal(GradientData.MaxKeys, GradientData.FromJson(eight).ColorKeys.Count);
    }

    [Fact]
    public void SnapTime()
    {
        Assert.Equal(0, GradientData.TimeToTicks(0));
        Assert.Equal(16384, GradientData.TimeToTicks(0.25));
        Assert.Equal(21627, GradientData.TimeToTicks(0.33));
        Assert.Equal(32768, GradientData.TimeToTicks(0.5));
        Assert.Equal(65535, GradientData.TimeToTicks(1));

        for (var ticks = 0; ticks <= 65535; ticks++)
        {
            Assert.Equal(ticks, GradientData.TimeToTicks(GradientData.TimeFromTicks(ticks)));
        }

        var snapped = GradientData.SnapTime(0.25);
        Assert.Equal(GradientData.TimeFromTicks(16384), snapped);
        Assert.Equal(snapped, GradientData.SnapTime(snapped));
    }
}

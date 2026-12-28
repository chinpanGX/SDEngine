using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>曲線、色の変化、値の決め方、色の決め方の、シーンのファイルの読み書き。</summary>
public class SceneYamlValuesTests
{
    private static readonly SchemaDocument s_schema = SampleScenes.LoadSchema();

    private static SceneDocument Load(string yaml)
    {
        var scene = new SceneDocument();
        scene.ReplaceAll(SceneYaml.Read(yaml, s_schema));
        return scene;
    }

    private static ComponentData Values(SceneDocument scene)
    {
        return scene.Find(SampleScenes.ParticleValuesId)!.Components.Single(component => component.TypeName == SampleScenes.ParticleValuesType);
    }

    // 最初のエンティティ（Values）の、項目の行を置き換える。value が null なら、行ごと消す。
    private static string ReplaceLine(string yaml, string key, string? value)
    {
        var pattern = new Regex($"^(\\s*){key}: .*\\n", RegexOptions.Multiline);
        Assert.Matches(pattern, yaml);
        return pattern.Replace(yaml, match => value is null ? string.Empty : $"{match.Groups[1].Value}{key}: {value}\n", 1);
    }

    private static string SampleYaml(Action<ComponentData>? edit = null)
    {
        return SceneYaml.Write(SampleScenes.ParticleValues(s_schema, edit), s_schema);
    }

    [Fact]
    public void Round_trip()
    {
        (double, double, double, double)[] eight = [.. Enumerable.Range(0, 8).Select(index => (index / 7.0, index / 8.0, 0.5, 1.0))];
        var gradients = new[]
        {
            SampleScenes.GradientJson(GradientMode.Blend, [], []),
            SampleScenes.GradientJson(GradientMode.Fixed, [(0.5, 0.25, 0.5, 2)], [(0.5, 0.75)]),
            SampleScenes.GradientJson(GradientMode.Blend, eight, [.. eight.Select(key => (key.Item1, key.Item2))]),
        };
        var curves = new[] { SampleScenes.CurveJson(2, 2), SampleScenes.CurveJson(4, 8, (0, 0, 0, 1), (0.5, 1, 1, -1), (1, 0, 0, 0)) };
        var yamls = new List<string> { SampleYaml() };
        foreach (var gradient in gradients)
        {
            foreach (var curve in curves)
            {
                foreach (var state in s_schema.FindEnum("MinMaxCurveMode")!.Values)
                {
                    yamls.Add(SampleYaml(values =>
                    {
                        values.Set("fade", curve.DeepClone());
                        values.Set("ramp", gradient.DeepClone());
                        values.Set("amount", SampleScenes.MinMaxCurveJson(state.Name, 4, 1, curve.DeepClone(), curve.DeepClone()));
                        values.Set("amounts", new JsonArray());
                    }));
                }
                foreach (var state in s_schema.FindEnum("MinMaxGradientMode")!.Values)
                {
                    yamls.Add(SampleYaml(values =>
                    {
                        var tint = values.Get("tint")!.DeepClone().AsObject();
                        tint["minMaxState"] = state.Name;
                        tint["minGradient"] = gradient.DeepClone();
                        values.Set("tint", tint);
                    }));
                }
            }
        }

        Assert.Equal(4, s_schema.FindEnum("MinMaxCurveMode")!.Values.Count);
        Assert.Equal(5, s_schema.FindEnum("MinMaxGradientMode")!.Values.Count);
        foreach (var yaml in yamls)
        {
            Assert.Equal(yaml, SceneYaml.Write(Load(yaml), s_schema));
        }
    }

    [Fact]
    public void Missing_fields_use_the_struct_default()
    {
        var partial = Values(Load(ReplaceLine(SampleYaml(), "m_Amount", "{minMaxState: 3, minScalar: 2}"))).Get("amount")!;
        Assert.Equal("TwoConstants", partial["minMaxState"]!.GetValue<string>());
        Assert.Equal(2.0, partial["minScalar"]!.GetValue<double>());
        // コンポーネントの既定値の 5 ではなく、構造体の既定値の 0。
        Assert.Equal(0.0, partial["scalar"]!.GetValue<double>());
        Assert.Empty(partial["maxCurve"]!["keys"]!.AsArray());
        Assert.Empty(partial["minCurve"]!["keys"]!.AsArray());

        var absent = Values(Load(ReplaceLine(SampleYaml(), "m_Amount", null))).Get("amount")!;
        Assert.Equal(5.0, absent["scalar"]!.GetValue<double>());
    }

    [Fact]
    public void Unknown_fields_are_refused()
    {
        Assert.Throws<SceneYamlException>(() => Load(ReplaceLine(SampleYaml(), "m_Amount", "{minMaxState: 3, foo: 1}")));
        Assert.Throws<SceneYamlException>(() => Load(ReplaceLine(SampleYaml(), "m_Fade", "{m_Curve: [], foo: 1}")));
    }

    // C++ の ComponentYamlValuesTests も同じファイルを読む。
    [Fact]
    public void Bad_gradients_are_refused()
    {
        var root = JsonNode.Parse(File.ReadAllText(SampleScenes.ParticleDataPath("gradient_invalid.json")))!;
        var cases = root["gradients"]!.AsArray();
        Assert.Equal(13, cases.Count);
        foreach (var entry in cases)
        {
            var yaml = ReplaceLine(SampleYaml(), "m_Ramp", entry!["yaml"]!.GetValue<string>());
            var exception = Record.Exception(() => Load(yaml));
            Assert.True(exception is SceneYamlException, entry["name"]!.GetValue<string>());
        }

        // 同じ時間の点、点の数 0、点の数 8 は読める。
        (double, double, double, double)[] eight = [.. Enumerable.Range(0, 8).Select(index => (0.5, index / 8.0, 0.0, 0.0))];
        JsonNode[] good =
        [
            SampleScenes.GradientJson(GradientMode.Blend, [(0.5, 1, 0, 0), (0.5, 0, 1, 0)], [(0.5, 1), (0.5, 0)]),
            SampleScenes.GradientJson(GradientMode.Blend, [], []),
            SampleScenes.GradientJson(GradientMode.Fixed, eight, []),
        ];
        foreach (var gradient in good)
        {
            var read = Values(Load(SampleYaml(values => values.Set("ramp", gradient.DeepClone())))).Get("ramp");
            Assert.True(JsonNode.DeepEquals(gradient, read), gradient.ToJsonString());
        }
    }
}

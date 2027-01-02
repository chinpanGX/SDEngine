using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests;

// Particle System と Particle System Renderer の全部の項目を、既定と違う値にしたシーン。
// C++ の ParticleSystemComponentTests が同じファイルを読み、同じ値を前提にする。値を変えるときは、両方を直す。
public class ParticleSystemSceneTests
{
    private const string Path = "Tests/Data/Particles/all_fields.scene";
    private const string System = "ParticleSystem";
    private const string Renderer = "ParticleSystemRenderer";

    private static readonly SchemaDocument s_schema = SampleScenes.LoadSchema();

    private static JsonObject K1() => SampleScenes.CurveJson(2, 2, (0, 0.25, 0, 1), (1, 0.75, 1, 0));

    private static JsonObject K2() => SampleScenes.CurveJson(2, 2, (0, 1, 0, 0), (1, 0.5, 0, 0));

    private static JsonObject Constant(double scalar) => SampleScenes.MinMaxCurveJson("Constant", scalar);

    private static JsonObject Burst(double time, JsonObject count, int cycles, double interval, double probability)
    {
        return new JsonObject
        {
            ["time"] = time, ["count"] = count, ["cycles"] = cycles, ["interval"] = interval, ["probability"] = probability,
        };
    }

    // 書いていない中の項目（使わない色や色の変化）は、既定のままにする。
    private static JsonNode Gradient(ComponentData system, string field, string state, params (string Key, JsonNode Value)[] edits)
    {
        var value = system.Get(field)!.DeepClone().AsObject();
        value["minMaxState"] = state;
        foreach (var (key, edit) in edits)
        {
            value[key] = edit;
        }

        return value;
    }

    private static ComponentData AllFieldsSystem()
    {
        var system = ComponentData.CreateDefault(s_schema, System);
        foreach (var name in new[] { "enabled", "looping", "playOnAwake", "autoRandomSeed", "emissionEnabled", "shapeEnabled",
            "limitVelocityMultiplyDragBySize", "limitVelocityMultiplyDragByVelocity", "noiseDamping" })
        {
            system.Set(name, false);
        }

        foreach (var name in new[] { "prewarm", "colorOverLifetimeEnabled", "sizeOverLifetimeEnabled", "rotationOverLifetimeEnabled", "textureSheetAnimationEnabled",
            "velocityOverLifetimeEnabled", "forceOverLifetimeEnabled", "forceOverLifetimeRandomized", "limitVelocityOverLifetimeEnabled", "noiseEnabled",
            "collisionEnabled", "collisionSendMessages", "subEmittersEnabled" })
        {
            system.Set(name, true);
        }

        system.Set("duration", 3.0);
        system.Set("simulationSpeed", 2.0);
        system.Set("maxParticles", 250);
        system.Set("randomSeed", 12345);
        system.Set("startDelay", SampleScenes.MinMaxCurveJson("TwoConstants", 0.5, 0.25));
        system.Set("startLifetime", Constant(2));
        system.Set("startSpeed", SampleScenes.MinMaxCurveJson("Curve", 8, 0, K1()));
        system.Set("startSize", SampleScenes.MinMaxCurveJson("TwoCurves", 3, 0, K1(), K2()));
        system.Set("startRotation", Constant(90));
        system.Set("gravityModifier", Constant(0.5));
        system.Set("startColor", Gradient(
            system, "startColor", "TwoColors",
            ("maxColor", new JsonArray(1.0, 0.5, 0.25, 0.75)), ("minColor", new JsonArray(0.25, 0.5, 1.0, 0.5))));
        system.Set("simulationSpace", "World");
        system.Set("deltaTime", "Unscaled");
        system.Set("scalingMode", "Hierarchy");
        system.Set("stopAction", "Destroy");
        system.Set("rateOverTime", Constant(30));
        system.Set("rateOverDistance", Constant(4));
        system.Set("bursts", new JsonArray(
            Burst(0.25, SampleScenes.MinMaxCurveJson("TwoConstants", 20, 10), 3, 0.5, 0.75),
            Burst(1.5, Constant(7), 0, 0.125, 0.25)));
        system.Set("shapeType", "Box");
        system.Set("shapeAngle", 40.0);
        system.Set("shapeRadius", 2.5);
        system.Set("shapeRadiusThickness", 0.5);
        system.Set("shapeArc", 180.0);
        system.Set("shapePosition", new JsonArray(1.0, 2.0, 3.0));
        system.Set("shapeRotation", new JsonArray(10.0, 20.0, 30.0));
        system.Set("shapeScale", new JsonArray(2.0, 3.0, 4.0));
        system.Set("colorOverLifetime", Gradient(
            system, "colorOverLifetime", "TwoGradients",
            ("maxGradient", SampleScenes.GradientJson(GradientMode.Fixed, [(0, 1, 0, 0), (1, 0, 0, 1)], [(0, 1), (1, 0.5)])),
            ("minGradient", SampleScenes.GradientJson(GradientMode.Blend, [(0, 0, 1, 0), (1, 1, 1, 0)], [(0, 0.25), (1, 1)]))));
        system.Set("sizeOverLifetime", SampleScenes.MinMaxCurveJson("TwoConstants", 2, 0.5));
        system.Set("rotationOverLifetime", Constant(180));
        system.Set("textureSheetTilesX", 4);
        system.Set("textureSheetTilesY", 2);
        system.Set("textureSheetFrameOverTime", SampleScenes.MinMaxCurveJson("TwoConstants", 0.75, 0.25));
        system.Set("textureSheetStartFrame", Constant(0.5));
        system.Set("textureSheetCycles", 3);
        system.Set("velocityOverLifetimeX", Constant(1.5));
        system.Set("velocityOverLifetimeY", Constant(-2));
        system.Set("velocityOverLifetimeZ", Constant(0.25));
        system.Set("velocityOverLifetimeSpace", "World");
        system.Set("forceOverLifetimeX", SampleScenes.MinMaxCurveJson("TwoConstants", 3, -3));
        system.Set("forceOverLifetimeY", SampleScenes.MinMaxCurveJson("TwoConstants", 4, 1));
        system.Set("forceOverLifetimeZ", SampleScenes.MinMaxCurveJson("TwoConstants", 5, 2));
        system.Set("forceOverLifetimeSpace", "World");
        system.Set("limitVelocitySpeed", Constant(6));
        system.Set("limitVelocityDampen", 0.5);
        system.Set("limitVelocityDrag", Constant(0.75));
        system.Set("noiseStrength", Constant(2.5));
        system.Set("noiseFrequency", 0.75);
        system.Set("noiseOctaves", 3);
        system.Set("collisionType", "World");
        system.Set("collisionPlanes", new JsonArray(new JsonObject { ["entity"] = SampleScenes.RootId.ToString() }));
        system.Set("collisionDampen", Constant(0.25));
        system.Set("collisionBounce", SampleScenes.MinMaxCurveJson("TwoConstants", 0.75, 0.5));
        system.Set("collisionLifetimeLoss", Constant(0.125));
        system.Set("collisionRadiusScale", 0.5);
        system.Set("collisionCollidesWith", 0x105);
        system.Set("subEmitters", new JsonArray(
            new JsonObject
            {
                ["system"] = new JsonObject { ["entity"] = SampleScenes.RootId.ToString() }, ["type"] = "Death",
                ["inheritColor"] = true, ["inheritSize"] = false, ["inheritRotation"] = true, ["inheritLifetime"] = false,
                ["emitProbability"] = 0.25,
            },
            new JsonObject
            {
                ["system"] = null, ["type"] = "Collision",
                ["inheritColor"] = false, ["inheritSize"] = true, ["inheritRotation"] = false, ["inheritLifetime"] = true,
                ["emitProbability"] = 1.0,
            }));
        return system;
    }

    private static ComponentData AllFieldsRenderer()
    {
        var renderer = ComponentData.CreateDefault(s_schema, Renderer);
        renderer.Set("enabled", false);
        renderer.Set("material", new AssetRef("22222222222222222222222222222222", 2100000).ToJson());
        renderer.Set("sortMode", "YoungestInFront");
        renderer.Set("minParticleSize", 0.125);
        renderer.Set("maxParticleSize", 0.75);
        renderer.Set("renderMode", "Mesh");
        renderer.Set("renderAlignment", "Velocity");
        renderer.Set("speedScale", 0.25);
        renderer.Set("lengthScale", -3);
        renderer.Set("mesh", new AssetRef("33333333333333333333333333333333", 4300000).ToJson());
        return renderer;
    }

    private static SceneDocument AllFields()
    {
        var scene = new SceneDocument();
        scene.CreateEntity(SampleScenes.RootId, null, 0, [
            SampleScenes.Info(s_schema, "Root"),
            ComponentData.CreateDefault(s_schema, "Transform"),
            AllFieldsSystem(),
            AllFieldsRenderer(),
        ]);
        return scene;
    }

    [Fact]
    public void Every_field_differs_from_the_default()
    {
        foreach (var component in new[] { AllFieldsSystem(), AllFieldsRenderer() })
        {
            var defaults = ComponentData.CreateDefault(s_schema, component.TypeName);
            var fields = s_schema.Components.Single(type => type.TypeName == component.TypeName).Fields;
            Assert.NotEmpty(fields);
            Assert.All(fields, field => Assert.False(
                JsonNode.DeepEquals(component.Get(field.Name), defaults.Get(field.Name)), $"{component.TypeName}.{field.Name}"));
        }

        var burstFields = s_schema.Structs.Single(type => type.Name == "ParticleBurst").Fields;
        var bursts = AllFieldsSystem().Get("bursts")!.AsArray();
        Assert.Equal(5, burstFields.Count);
        Assert.Equal(2, bursts.Count);
        Assert.All(bursts, burst => Assert.All(burstFields, field => Assert.False(
            JsonNode.DeepEquals(burst![field.Name], field.DefaultValue), $"ParticleBurst.{field.Name}")));
    }

    [Fact]
    public void The_file_is_what_SceneYaml_writes()
    {
        Assert.Equal(RepoFile.Read(Path), SceneYaml.Write(AllFields(), s_schema));
    }

    [Fact]
    public void Round_trip()
    {
        var text = RepoFile.Read(Path);
        var scene = new SceneDocument();
        scene.ReplaceAll(SceneYaml.Read(text, s_schema));

        Assert.Equal(text, SceneYaml.Write(scene, s_schema));

        var written = AllFields().Find(SampleScenes.RootId)!;
        var read = scene.Find(SampleScenes.RootId)!;
        Assert.Equal(written.Components.Select(component => component.TypeName), read.Components.Select(component => component.TypeName));
        foreach (var typeName in new[] { System, Renderer })
        {
            var expected = written.FindComponent(typeName)!;
            var actual = read.FindComponent(typeName)!;
            Assert.Equal(expected.Values.Keys.Order(), actual.Values.Keys.Order());
            Assert.All(expected.Values, pair => Assert.True(
                JsonNode.DeepEquals(pair.Value, actual.Get(pair.Key)), $"{typeName}.{pair.Key}: {actual.Get(pair.Key)?.ToJsonString()}"));
        }
    }
}

using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using Xunit;

namespace SDEngine.Editor.Tests.Sync;

/// <summary>ドキュメントの digest の置き場の偽物。</summary>
internal sealed class FakeDocumentSource : ISyncDocumentSource
{
    private readonly Dictionary<string, (string Yaml, ulong Digest)> _documents = [];

    public void Add(string kind, string guid, string yaml, ulong digest)
    {
        _documents[kind + ":" + guid] = (yaml, digest);
    }

    public bool HasKind(string kind) => kind == VolumeProfileDigest.Kind;

    public ulong? GetDigest(string kind, string guid) => _documents.TryGetValue(kind + ":" + guid, out var found) ? found.Digest : null;

    public string? GetYaml(string kind, string guid) => _documents.TryGetValue(kind + ":" + guid, out var found) ? found.Yaml : null;
}

/// <summary>
/// 共有のテスト用データ（Tests/Data/Sync/）を作る見本と、命令の台本を SceneDocument に当てる補助。
/// C++ のテスト（SceneDigestTests、FullVersusIncrementalTests）が同じファイルを読んで、同じ値になることを確かめる。
/// </summary>
internal static class SyncSamples
{
    public const string ProfileGuid = "b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1";

    public static string DataPath(string name) => Path.Combine(RepoFile.Root, "Tests", "Data", "Sync", name);

    public static SceneDocument BuildDigestScene(SchemaDocument schema)
    {
        var scene = SampleScenes.InspectorBasic(schema);
        var volume = ComponentData.CreateDefault(schema, "Volume");
        volume.Set("profile", JsonValue.Create(ProfileGuid));
        volume.Set("weight", JsonValue.Create(0.75));
        scene.CreateEntity(EntityId.Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a104"), SampleScenes.CubeId, 0, [
            SampleScenes.Info(schema, "Global Volume"),
            SampleScenes.Transform(schema, [0, 0.5f, 0], [0, 0, 0, 1], [1, 1, 1]),
            volume,
        ]);
        return scene;
    }

    public static VolumeProfileDocument BuildProfile(SchemaDocument schema)
    {
        var profile = new VolumeProfileDocument(schema, path: null);
        VolumeProfileCommands.AddComponent(profile, "DummyOverrideA").Do();
        VolumeProfileCommands.Set(profile, "DummyOverrideA", "strength", true, JsonValue.Create(0.5)).Do();
        VolumeProfileCommands.AddComponent(profile, "DummyOverrideB").Do();
        return profile;
    }

    /// <summary>台本の命令（Envelope の JSON）を、ドキュメントに当てる。ランタイムの SceneCommandApplier と同じ意味。</summary>
    public static void Apply(SceneDocument scene, SchemaDocument schema, string type, JsonObject body)
    {
        switch (type)
        {
            case "CreateEntity":
                var components = new List<ComponentData>();
                foreach (var (name, values) in body["components"]!.AsObject())
                {
                    components.Add(Build(schema, name, values!.AsObject()));
                }
                var parent = body["parent"]!.GetValue<string>();
                scene.CreateEntity(
                    EntityId.Parse(body["guid"]!.GetValue<string>()),
                    parent.Length == 0 ? null : EntityId.Parse(parent), body["index"]!.GetValue<int>(), components);
                break;
            case "DestroyEntity":
                scene.DestroyEntity(EntityId.Parse(body["guid"]!.GetValue<string>()));
                break;
            case "Reparent":
                var newParent = body["parent"]!.GetValue<string>();
                scene.Reparent(
                    EntityId.Parse(body["guid"]!.GetValue<string>()),
                    newParent.Length == 0 ? null : EntityId.Parse(newParent), body["index"]!.GetValue<int>());
                break;
            case "AddComponent":
                scene.AddComponent(
                    EntityId.Parse(body["guid"]!.GetValue<string>()),
                    Build(schema, body["component"]!.GetValue<string>(), body["data"]!.AsObject()));
                break;
            case "RemoveComponent":
                scene.RemoveComponent(EntityId.Parse(body["guid"]!.GetValue<string>()), body["component"]!.GetValue<string>());
                break;
            case "SetFields":
                scene.SetFields(
                    EntityId.Parse(body["guid"]!.GetValue<string>()), body["component"]!.GetValue<string>(),
                    [.. body["fields"]!.AsObject().Select(pair => (pair.Key, pair.Value?.DeepClone()))]);
                break;
            case "Batch":
                foreach (var item in body["commands"]!.AsArray())
                {
                    Apply(scene, schema, item!["type"]!.GetValue<string>(), item["body"]!.AsObject());
                }
                break;
            default:
                throw new InvalidOperationException($"知らない命令: {type}");
        }
    }

    private static ComponentData Build(SchemaDocument schema, string type, JsonObject values)
    {
        var component = ComponentData.CreateDefault(schema, type);
        foreach (var (name, value) in values)
        {
            component.Set(name, value?.DeepClone());
        }
        return component;
    }
}

public class SceneDigestTests
{
    private static string Hex(ulong value) => Hash64.Format(value);

    [Fact]
    public void Digest_DoesNotDependOnTheOrderOfTheComponentsOrOfTheEntitiesInTheMap()
    {
        var schema = SampleScenes.LoadSchema();
        var first = SampleScenes.InspectorBasic(schema);
        var second = SampleScenes.InspectorBasic(schema);

        // 同じ内容でも、Cube のコンポーネントの並びを替える。
        second.RemoveComponent(SampleScenes.CubeId, "MeshRenderer");
        second.AddComponent(SampleScenes.CubeId, ComponentData.CreateDefault(schema, "MeshRenderer"), 0);

        Assert.Equal(SceneDigest.Compute(first, schema), SceneDigest.Compute(second, schema));
    }

    [Fact]
    public void Digest_ChangesWhenOneFieldOrTheSiblingOrderChanges()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = SampleScenes.InspectorBasic(schema);
        var before = SceneDigest.Compute(scene, schema);

        scene.SetFields(SampleScenes.CubeId, "Transform", [("localPosition", new JsonArray(0.0, 0.0, 1.0))]);
        var moved = SceneDigest.Compute(scene, schema);
        Assert.NotEqual(before, moved);

        scene.Reparent(SampleScenes.CubeId, null, 0);
        Assert.NotEqual(moved, SceneDigest.Compute(scene, schema));
        Assert.Equal(3u, SceneDigest.Compute(scene, schema).EntityCount);
    }

    // 変わったエンティティだけ計算し直す控え。結果は、控え無しの値と同じ。
    [Fact]
    public void DigestCache_RecomputesOnlyChangedEntitiesAndMatchesTheUncachedValue()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = SampleScenes.InspectorBasic(schema);
        var cache = new SceneDigestCache();

        var first = SceneDigest.Compute(scene, schema, cache: cache);
        Assert.Equal(SceneDigest.Compute(scene, schema), first);
        Assert.Equal((int)first.EntityCount, cache.RecomputedCount);

        // 何も変えなければ、1 つも計算し直さない。
        Assert.Equal(first, SceneDigest.Compute(scene, schema, cache: cache));
        Assert.Equal(0, cache.RecomputedCount);

        // 1 つのエンティティのフィールドを変えると、その 1 つだけ計算し直す。
        scene.SetFields(SampleScenes.CubeId, "Transform", [("localPosition", new JsonArray(0.0, 0.0, 1.0))]);
        var moved = SceneDigest.Compute(scene, schema, cache: cache);
        Assert.Equal(1, cache.RecomputedCount);
        Assert.NotEqual(first, moved);
        Assert.Equal(SceneDigest.Compute(scene, schema), moved);

        // 親子の付け替え（兄弟の位置が変わる）、追加、削除も、控え無しの値と同じになる。
        scene.Reparent(SampleScenes.CubeId, null, 0);
        Assert.Equal(SceneDigest.Compute(scene, schema), SceneDigest.Compute(scene, schema, cache: cache));
        var added = EntityId.NewId();
        scene.CreateEntity(added, null, 0, [SampleScenes.Info(schema, "Added"), SampleScenes.Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1])]);
        Assert.Equal(SceneDigest.Compute(scene, schema), SceneDigest.Compute(scene, schema, cache: cache));
        scene.DestroyEntity(added);
        Assert.Equal(SceneDigest.Compute(scene, schema), SceneDigest.Compute(scene, schema, cache: cache));

        // 別のシーンに同じ控えを使っても、そのシーンの値になる。
        var other = SampleScenes.InspectorBasic(schema);
        Assert.Equal(SceneDigest.Compute(other, schema), SceneDigest.Compute(other, schema, cache: cache));
    }

    [Fact]
    public void DigestCache_FollowsAComponentValueThatIsWrittenInPlace()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = SampleScenes.InspectorBasic(schema);
        var cache = new SceneDigestCache();
        var before = SceneDigest.Compute(scene, schema, cache: cache);

        var transform = scene.Find(SampleScenes.CubeId)!.FindComponent("Transform")!;
        ((JsonArray)transform.Get("localPosition")!)[0] = 5.0;
        transform.Touch();

        var after = SceneDigest.Compute(scene, schema, cache: cache);
        Assert.NotEqual(before, after);
        Assert.Equal(SceneDigest.Compute(scene, schema), after);
    }

    [Fact]
    public void Digest_TreatsNaNAndNegativeZeroByTheirBits()
    {
        var bytes = new DigestBytes();
        bytes.AppendFloat(float.NaN);
        bytes.AppendFloat(-0.0f);
        Assert.Equal("0000c07f00000080", Convert.ToHexStringLower(bytes.ToArray()));
    }

    [Fact]
    public void Digest_IncludesTheReferencedProfile_OnlyWhenTheSourceHasIt()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = SyncSamples.BuildDigestScene(schema);
        var profile = SyncSamples.BuildProfile(schema);
        var source = new FakeDocumentSource();

        var without = SceneDigest.Compute(scene, schema, source);
        Assert.Equal(without, SceneDigest.Compute(scene, schema));

        source.Add("VolumeProfile", SyncSamples.ProfileGuid, "", VolumeProfileDigest.Compute(profile, schema));
        var references = new List<(string, string)>();
        var with = SceneDigest.Compute(scene, schema, source, references);
        Assert.NotEqual(without, with);
        Assert.Equal([("VolumeProfile", SyncSamples.ProfileGuid)], references);
    }

    // 前の形の Texture（空の文字列と、GUID に直せなかったパス）は、Runtime が registry なしで読むと無参照になる。digest も無参照と同じにする。
    [Theory]
    [InlineData("")]
    [InlineData("Assets/Textures/Gone.png")]
    public void ProfileDigest_CountsAnUnresolvedLegacyTexturePathAsNoReference(string legacy)
    {
        var schema = SampleScenes.LoadSchema();
        var asNull = SyncSamples.BuildProfile(schema);
        VolumeProfileCommands.Set(asNull, "DummyOverrideB", "mask", true, null).Do();
        var asLegacy = SyncSamples.BuildProfile(schema);
        VolumeProfileCommands.Set(asLegacy, "DummyOverrideB", "mask", true, JsonValue.Create(legacy)).Do();

        Assert.Equal(VolumeProfileDigest.Compute(asNull, schema), VolumeProfileDigest.Compute(asLegacy, schema));
    }

    [Fact]
    public void ProfileDigest_KeepsEverySignificantBitOfA64BitFileId()
    {
        var schema = SampleScenes.LoadSchema();
        JsonObject Reference(long fileId) => new() { ["guid"] = "11111111111111111111111111111111", ["fileID"] = fileId };
        var a = SyncSamples.BuildProfile(schema);
        VolumeProfileCommands.Set(a, "DummyOverrideB", "mask", true, Reference(9007199254740992)).Do();
        var b = SyncSamples.BuildProfile(schema);
        VolumeProfileCommands.Set(b, "DummyOverrideB", "mask", true, Reference(9007199254740993)).Do();

        Assert.NotEqual(VolumeProfileDigest.Compute(a, schema), VolumeProfileDigest.Compute(b, schema));
    }

    // C++ の ComponentYamlValuesTests と SceneDigestTests も同じファイルを読む。再作りは SD_REGENERATE_SYNC_DATA=1 で、このテストを 1 回走らせる。
    [Fact]
    public void GradientAndStruct_MatchTheSharedFile()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = SampleScenes.ParticleValues(schema);
        var sceneYaml = SceneYaml.Write(scene, schema);
        var digest = SceneDigest.Compute(scene, schema);
        var expected = new JsonObject
        {
            ["entityCount"] = (int)digest.EntityCount,
            ["sceneDigest"] = Hex(digest.Value),
        };

        if (Environment.GetEnvironmentVariable("SD_REGENERATE_SYNC_DATA") == "1")
        {
            File.WriteAllText(SampleScenes.ParticleDataPath("minmax_component.scene"), sceneYaml);
            File.WriteAllText(SampleScenes.ParticleDataPath("minmax_expected.json"), expected.ToJsonString(new() { WriteIndented = true }) + "\n");
        }

        Assert.Equal(File.ReadAllText(SampleScenes.ParticleDataPath("minmax_component.scene")), sceneYaml);
        Assert.True(JsonNode.DeepEquals(
            JsonNode.Parse(File.ReadAllText(SampleScenes.ParticleDataPath("minmax_expected.json"))), expected));

        // ファイルから読み直しても、同じ digest になる（C++ はこの読み直しの結果と比べる）。
        var reloaded = new SceneDocument();
        reloaded.ReplaceAll(SceneYaml.Read(sceneYaml, schema));
        Assert.Equal(digest, SceneDigest.Compute(reloaded, schema));
        Assert.Equal(sceneYaml, SceneYaml.Write(reloaded, schema));
    }

    [Fact]
    public void EveryGradientField_ChangesTheDigest()
    {
        var schema = SampleScenes.LoadSchema();
        var original = SceneDigest.Compute(SampleScenes.ParticleValues(schema), schema);
        (string Name, Action<JsonObject> Edit)[] edits =
        [
            ("mode", ramp => ramp["mode"] = "Blend"),
            ("色の点の時間", ramp => ramp["colorKeys"]![1]!["time"] = 0.5),
            ("青", ramp => ramp["colorKeys"]![1]!["color"]![2] = 0.125),
            ("不透明度の点の時間", ramp => ramp["alphaKeys"]![0]!["time"] = 0.5),
            ("不透明度", ramp => ramp["alphaKeys"]![0]!["alpha"] = 0.75),
        ];
        foreach (var (name, edit) in edits)
        {
            var scene = SampleScenes.ParticleValues(schema, values =>
            {
                var ramp = values.Get("ramp")!.DeepClone().AsObject();
                edit(ramp);
                values.Set("ramp", ramp);
            });
            Assert.True(original != SceneDigest.Compute(scene, schema), name);
        }
    }

    // 共有のテスト用データ。再作りは SD_REGENERATE_SYNC_DATA=1 で、このテストを 1 回走らせる（新しいデータを作るときだけ）。
    [Fact]
    public void SharedDigestCases_MatchTheFileThatTheCppTestsAlsoRead()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = SyncSamples.BuildDigestScene(schema);
        var profile = SyncSamples.BuildProfile(schema);
        var sceneYaml = SceneYaml.Write(scene, schema);
        var profileYaml = VolumeProfileSerializer.Write(profile);
        var profileDigest = VolumeProfileDigest.Compute(profile, schema);
        var source = new FakeDocumentSource();
        source.Add("VolumeProfile", SyncSamples.ProfileGuid, profileYaml, profileDigest);
        var plain = SceneDigest.Compute(scene, schema);
        var withProfile = SceneDigest.Compute(scene, schema, source);

        var expected = new JsonObject
        {
            ["profileGuid"] = SyncSamples.ProfileGuid,
            ["entityCount"] = (int)plain.EntityCount,
            ["sceneDigest"] = Hex(plain.Value),
            ["sceneDigestWithProfile"] = Hex(withProfile.Value),
            ["profileDigest"] = Hex(profileDigest),
        };

        if (Environment.GetEnvironmentVariable("SD_REGENERATE_SYNC_DATA") == "1")
        {
            Directory.CreateDirectory(Path.GetDirectoryName(SyncSamples.DataPath("x"))!);
            File.WriteAllText(SyncSamples.DataPath("digest_scene.scene"), sceneYaml);
            File.WriteAllText(SyncSamples.DataPath("digest_profile.volumeprofile"), profileYaml);
            File.WriteAllText(SyncSamples.DataPath("digest_expected.json"), expected.ToJsonString(new() { WriteIndented = true }) + "\n");
        }

        Assert.Equal(File.ReadAllText(SyncSamples.DataPath("digest_scene.scene")), sceneYaml);
        Assert.Equal(File.ReadAllText(SyncSamples.DataPath("digest_profile.volumeprofile")), profileYaml);
        Assert.True(JsonNode.DeepEquals(
            JsonNode.Parse(File.ReadAllText(SyncSamples.DataPath("digest_expected.json"))), expected));

        // ファイルから読み直しても、同じ digest になる（C++ はこの読み直しの結果と比べる）。
        var reloaded = new SceneDocument();
        reloaded.ReplaceAll(SceneYaml.Read(sceneYaml, schema));
        Assert.Equal(plain, SceneDigest.Compute(reloaded, schema));
        Assert.Equal(profileDigest, VolumeProfileDigest.Compute(VolumeProfileSerializer.Read(profileYaml, schema), schema));
    }

    [Fact]
    public void EditScript_AppliedOneByOne_GivesTheSceneThatTheFileRecords()
    {
        var schema = SampleScenes.LoadSchema();
        var script = JsonNode.Parse(File.ReadAllText(SyncSamples.DataPath("edit_script_01.json")))!.AsObject();
        var scene = new SceneDocument();
        foreach (var command in script["commands"]!.AsArray())
        {
            SyncSamples.Apply(scene, schema, command!["type"]!.GetValue<string>(), command["body"]!.AsObject());
        }

        var digest = SceneDigest.Compute(scene, schema);
        Assert.Equal(script["finalSceneYaml"]!.GetValue<string>(), SceneYaml.Write(scene, schema));
        Assert.Equal((int)digest.EntityCount, script["entityCount"]!.GetValue<int>());
        Assert.Equal(script["digest"]!.GetValue<string>(), Hex(digest.Value));

        // 全体送り（YAML）で作ったシーンとも一致する。
        var full = new SceneDocument();
        full.ReplaceAll(SceneYaml.Read(script["finalSceneYaml"]!.GetValue<string>(), schema));
        Assert.Equal(digest, SceneDigest.Compute(full, schema));
    }

    // 台本の作り直し（新しい台本を足したときだけ）。SD_REGENERATE_SYNC_DATA=1 で 1 回走らせる。
    [Fact]
    public void EditScript_CanBeRegenerated()
    {
        if (Environment.GetEnvironmentVariable("SD_REGENERATE_SYNC_DATA") != "1")
        {
            return;
        }
        var schema = SampleScenes.LoadSchema();
        var script = JsonNode.Parse(File.ReadAllText(SyncSamples.DataPath("edit_script_01.json")))!.AsObject();
        var scene = new SceneDocument();
        foreach (var command in script["commands"]!.AsArray())
        {
            SyncSamples.Apply(scene, schema, command!["type"]!.GetValue<string>(), command["body"]!.AsObject());
        }
        var digest = SceneDigest.Compute(scene, schema);
        script["finalSceneYaml"] = SceneYaml.Write(scene, schema);
        script["entityCount"] = (int)digest.EntityCount;
        script["digest"] = Hex(digest.Value);
        File.WriteAllText(SyncSamples.DataPath("edit_script_01.json"), script.ToJsonString(new() { WriteIndented = true }) + "\n");
    }
}

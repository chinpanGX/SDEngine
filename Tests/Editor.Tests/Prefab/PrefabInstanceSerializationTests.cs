using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Tests.SceneFiles;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>シーンの中の Prefab のインスタンス（PrefabInstance のドキュメント）の読み書き。</summary>
public sealed class PrefabInstanceSerializationTests
{
    private const long InstanceFileId = 7001;
    private const string PrefabGuid = "0123456789abcdef0123456789abcdef";

    private static readonly SchemaDocument Schema = SampleScenes.LoadSchema();
    private static readonly SceneSerializer Serializer = new(Schema);

    private static EntityId Id(int n) => EntityId.Parse("aa" + new string('b', 28) + n.ToString("x2"));

    private static EntityData Entity(int n, EntityId? parent, string name, params ComponentData[] extra)
    {
        return new EntityData(Id(n), parent, [SceneFileFixtures.Info(Schema, name), SceneFileFixtures.Transform(Schema, n), .. extra]);
    }

    /// <summary>Box の下に Lid と Body。Body は、全フィールドを既定値と違う値にした MeshRenderer を持つ。</summary>
    private static PrefabAsset BoxPrefab()
    {
        var renderer = SceneFileFixtures.Mutated(Schema, Schema.FindComponent("MeshRenderer")!, Id(1));
        return new PrefabAsset([Entity(1, null, "Box"), Entity(2, Id(1), "Lid"), Entity(3, Id(1), "Body", renderer)]);
    }

    /// <summary>
    /// 普通のエンティティ Parent の下に、位置と名前を上書きして Light を足したインスタンスを置き、
    /// インスタンスの中の Lid の下に、普通のエンティティ Extra を足したシーン。
    /// </summary>
    private static (SceneDocument Scene, PrefabInstanceData Instance, EntityId Root) SceneWithInstance(PrefabAsset prefab)
    {
        var instance = new PrefabInstanceData(InstanceFileId, PrefabGuid);
        instance.Modifications.Add(new(SceneYaml.ComponentFileId(Id(1), "Transform"), "m_LocalPosition.x", "5"));
        instance.Modifications.Add(new(Id(1).LowBits(), "m_Name", "Renamed"));
        instance.AddedComponents.Add(new(Id(1).LowBits(), "Light"));

        var built = PrefabInstanceBuilder.Build(prefab, instance, Schema);
        var root = built[0].Id;
        var lid = built[1].Id;
        var scene = new SceneDocument();
        scene.ReplaceAll([Entity(20, null, "Parent"), .. built, Entity(21, lid, "Extra")]);
        scene.Reparent(root, Id(20), 0);
        // 型情報の既定値は、ファイルを通すと float に丸まって比べられないので、既定値と違う float の値にする。
        scene.AddComponent(root, SceneFileFixtures.Mutated(Schema, Schema.FindComponent("Light")!, Id(20)));
        return (scene, instance, root);
    }

    private static SceneDocument ReadBack(string text, PrefabAsset prefab)
    {
        var read = new SceneDocument();
        read.ReplaceAll(Serializer.Deserialize(text, out _, guid => guid == PrefabGuid ? prefab : null));
        return read;
    }

    [Fact]
    public void SceneWithOverriddenInstance_RoundTrips()
    {
        var prefab = BoxPrefab();
        var (scene, instance, root) = SceneWithInstance(prefab);

        var text = Serializer.Serialize(scene);
        var read = ReadBack(text, prefab);

        // エンティティ（親子、コンポーネント、値）が同じ。
        SceneFileFixtures.AssertSameData(scene, read);
        var readRoot = read.Find(root)!;
        Assert.Equal("Renamed", new EntityInfoView(readRoot.FindComponent("EntityInfo")!).Name);
        // x だけが上書きの値で、y と z は元の Prefab のまま。
        Assert.Equal("[5,1.5,-1]", readRoot.FindComponent("Transform")!.Get("localPosition")!.ToJsonString());
        Assert.NotNull(readRoot.FindComponent("Light"));

        // 上書きの一覧が同じ。
        var readInstance = readRoot.PrefabLink!.Instance;
        Assert.Equal(InstanceFileId, readInstance.FileId);
        Assert.Equal(PrefabGuid, readInstance.SourcePrefab);
        Assert.Equal(instance.Modifications, readInstance.Modifications);
        Assert.Equal(instance.AddedComponents, readInstance.AddedComponents);
        Assert.Empty(readInstance.RemovedComponents);
        Assert.Empty(readInstance.RemovedGameObjects);

        // どのエンティティがインスタンスの中かと、元の Prefab の中の fileID が同じ。普通のエンティティは null。
        Assert.Equal(
            scene.Entities().Select(entity => entity.PrefabLink?.SourceFileId),
            read.Entities().Select(entity => entity.PrefabLink?.SourceFileId));
        Assert.Equal(
            [null, Id(1).LowBits(), Id(2).LowBits(), null, Id(3).LowBits()],
            read.Entities().Select(entity => entity.PrefabLink?.SourceFileId));
        Assert.All(read.Entities().Where(entity => entity.PrefabLink is not null), entity => Assert.Same(readInstance, entity.PrefabLink!.Instance));

        Assert.Equal(text, Serializer.Serialize(read));   // もう一度書いても変わらない
    }

    [Fact]
    public void WrittenScene_HasNoGameObjectDocumentsForInstanceContents()
    {
        var prefab = BoxPrefab();
        var (scene, _, _) = SceneWithInstance(prefab);

        var text = Serializer.Serialize(scene);

        Assert.Contains($"--- !u!1001 &{InstanceFileId}\n", text);
        Assert.Contains($"m_SourcePrefab: {{fileID: 100100000, guid: {PrefabGuid}, type: 3}}", text);
        // Prefab を指す参照（上書きの対象、stripped の元、足したものの先）は、どれも Unity と同じ type 3。
        Assert.DoesNotContain($"guid: {PrefabGuid}, type: 2}}", text);
        var members = scene.Entities().Where(entity => entity.PrefabLink is not null).ToList();
        Assert.Equal(3, members.Count);
        // インスタンスの中のエンティティは、GameObject のドキュメントにならない（GUID がファイルのどこにも出ない）。
        Assert.All(members, member => Assert.DoesNotContain(member.Id.ToString(), text));
        // stripped でない GameObject は、普通のエンティティ（Parent と Extra）だけ。
        Assert.Equal(2, Regex.Matches(text, @"^--- !u!1 &-?\d+$", RegexOptions.Multiline).Count);
        // stripped は、指す必要があるものだけ: Light を足した根の GameObject と、親を持つ根と子を足した Lid の Transform。
        Assert.Single(Regex.Matches(text, @"^--- !u!1 &-?\d+ stripped$", RegexOptions.Multiline));
        Assert.Equal(2, Regex.Matches(text, @"^--- !u!4 &-?\d+ stripped$", RegexOptions.Multiline).Count);
    }

    [Fact]
    public void PrefabReferenceType_ReadsBothOldAndNewForm_AndWritesNewForm()
    {
        var prefab = BoxPrefab();
        var (scene, _, _) = SceneWithInstance(prefab);
        var text = Serializer.Serialize(scene);

        // 前の版が書いた type 2 のファイルも読め、書き直すと type 3 になる。
        var oldText = text.Replace($"guid: {PrefabGuid}, type: 3}}", $"guid: {PrefabGuid}, type: 2}}", StringComparison.Ordinal);
        Assert.NotEqual(text, oldText);

        Assert.Equal(text, Serializer.Serialize(ReadBack(oldText, prefab)));
        Assert.Equal(text, Serializer.Serialize(ReadBack(text, prefab)));
    }

    [Fact]
    public void RemovedObjects_RoundTrip_AndMissingPrefabIsRejected()
    {
        var prefab = BoxPrefab();
        var instance = new PrefabInstanceData(InstanceFileId, PrefabGuid);
        instance.RemovedGameObjects.Add(Id(2).LowBits());
        instance.RemovedComponents.Add(SceneYaml.ComponentFileId(Id(3), "MeshRenderer"));
        var scene = new SceneDocument();
        scene.ReplaceAll(PrefabInstanceBuilder.Build(prefab, instance, Schema));

        // 消した Lid は出ず、Body の MeshRenderer も無い。
        Assert.Equal(["Box", "Body"], scene.Entities().Select(entity => new EntityInfoView(entity.FindComponent("EntityInfo")!).Name));
        Assert.All(scene.Entities(), entity => Assert.Null(entity.FindComponent("MeshRenderer")));

        var text = Serializer.Serialize(scene);
        var read = ReadBack(text, prefab);

        SceneFileFixtures.AssertSameData(scene, read);
        var readInstance = read.Roots.Select(id => read.Find(id)!).Single().PrefabLink!.Instance;
        Assert.Equal(instance.RemovedGameObjects, readInstance.RemovedGameObjects);
        Assert.Equal(instance.RemovedComponents, readInstance.RemovedComponents);
        Assert.DoesNotContain(" stripped", text);   // 外から中を指すものが無い
        Assert.Equal(text, Serializer.Serialize(read));

        // 元の Prefab が引けないと、中身を作れない。上書きを失わないよう、読むのをやめる。
        Assert.Throws<SceneYamlException>(() => Serializer.Deserialize(text, out _));
    }
}

using System.Numerics;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using Xunit;

namespace SDEngine.Editor.Tests.SceneFiles;

// FR-TOON-06 受け入れ条件: 保存 → 読み込みでポーズが一致する（D-TST-04: 完全一致）
public sealed class PoseSerializationTests : IDisposable
{
    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-pose-" + Guid.NewGuid().ToString("N"));

    public PoseSerializationTests()
    {
        Directory.CreateDirectory(_folder);
    }

    public void Dispose()
    {
        Directory.Delete(_folder, recursive: true);
    }

    [Fact]
    public void BonePoses_RoundTripThroughTheSceneFileExactly()
    {
        var serializer = new SceneSerializer(SampleScenes.LoadSchema());
        var scene = new SceneDocument();
        serializer.Load(Path.Combine(RepoFile.Root, "Tests", "Scenes", "test_skinning_pose.scene"), scene);

        // ボーンにポーズを付ける。
        var bone = scene.Entities().First(e => new EntityInfoView(e.FindComponent("EntityInfo")!).Name == "J_Bip_L_UpperArm");
        var rotation = Quaternion.Normalize(Quaternion.CreateFromAxisAngle(Vector3.UnitZ, 0.7f));
        new TransformView(bone.FindComponent("Transform")!).LocalRotation = rotation;

        var first = Path.Combine(_folder, "first.scene");
        serializer.Save(scene, first);
        var loaded = new SceneDocument();
        serializer.Load(first, loaded);
        var second = Path.Combine(_folder, "second.scene");
        serializer.Save(loaded, second);

        Assert.Equal(scene.EntityCount, loaded.EntityCount);
        foreach (var entity in scene.Entities())
        {
            var before = new TransformView(entity.FindComponent("Transform")!);
            var after = new TransformView(loaded.Find(entity.Id)!.FindComponent("Transform")!);
            Assert.Equal(before.LocalRotation, after.LocalRotation);
            Assert.Equal(before.LocalPosition, after.LocalPosition);
        }
        Assert.Equal(rotation, new TransformView(loaded.Find(bone.Id)!.FindComponent("Transform")!).LocalRotation);
        // SkinnedMeshRenderer の bones（エンティティ参照の並び）が保たれる。
        var skinned = scene.Entities().Where(e => e.FindComponent("SkinnedMeshRenderer") != null).ToList();
        Assert.NotEmpty(skinned);
        foreach (var entity in skinned)
        {
            Assert.Equal(
                entity.FindComponent("SkinnedMeshRenderer")!.Get("bones")!.ToJsonString(),
                loaded.Find(entity.Id)!.FindComponent("SkinnedMeshRenderer")!.Get("bones")!.ToJsonString());
        }
        Assert.Equal(File.ReadAllBytes(first), File.ReadAllBytes(second));
    }
}

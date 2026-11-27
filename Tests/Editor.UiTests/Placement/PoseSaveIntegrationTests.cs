using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Placement;

// FR-TOON-06（L2。D-TST-10）。ボーンにポーズを付けて保存、読み込み直し、全体送りしたとき、
// 実際の Runtime.exe --null-render のワールドのボーンの Transform がエディタの値と一致する。
public sealed class PoseSaveIntegrationTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);

    [Fact]
    public async Task SavedBonePose_IsRestoredInTheRuntimeAfterLoading()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var serializer = new SceneSerializer(schema);
        var source = new SceneDocument();
        serializer.Load(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "test_skinning_pose.scene"), source);
        var bone = source.Entities().First(e => new EntityInfoView(e.FindComponent("EntityInfo")!).Name == "J_Bip_L_UpperArm");
        var posed = Quaternion.Normalize(Quaternion.CreateFromAxisAngle(Vector3.UnitZ, 0.7f));
        new TransformView(bone.FindComponent("Transform")!).LocalRotation = posed;

        var path = Path.Combine(Path.GetTempPath(), "sdengine-pose-" + Guid.NewGuid().ToString("N") + ".scene");
        try
        {
            serializer.Save(source, path);
            var scene = new SceneDocument();
            serializer.Load(path, scene);

            using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--null-render"]);
            using var session = new SyncSession(
                manager.Channel, scene, schema, null, TimeProvider.System,
                new SyncSessionOptions { DigestInterval = TimeSpan.FromMilliseconds(200) });
            manager.AttachSync(session);
            using var client = new RuntimeQueryClient(manager.Channel);
            manager.Start();
            await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);

            // 全ボーンの Transform（位置と回転）が、エディタの値と一致する。
            foreach (var id in scene.Entities().Select(e => e.Id))
            {
                var transform = new TransformView(scene.Find(id)!.FindComponent("Transform")!);
                var rotation = transform.LocalRotation;
                var position = transform.LocalPosition;
                await WaitAsync(client, id, result =>
                    Matches(result, "localRotation", [rotation.X, rotation.Y, rotation.Z, rotation.W]) &&
                    Matches(result, "localPosition", [position.X, position.Y, position.Z]), "ボーンの Transform");
            }
            var skinned = scene.Entities().First(e => e.FindComponent("SkinnedMeshRenderer") != null);
            var dump = await WaitAsync(client, skinned.Id, result => result.Found, "メッシュ");
            Assert.NotNull(dump.Components?["SkinnedMeshRenderer"]);
        }
        finally
        {
            File.Delete(path);
        }
    }

    private static bool Matches(DumpWorldResult result, string field, double[] want)
    {
        var actual = result.Found ? result.Components?["Transform"]?[field] : null;
        return actual is JsonArray array
            && array.Count == want.Length
            && array.Zip(want).All(pair => Math.Abs(pair.First!.GetValue<double>() - pair.Second) < 1e-4);
    }

    private static async Task<DumpWorldResult> WaitAsync(RuntimeQueryClient client, EntityId id, Func<DumpWorldResult, bool> condition, string what)
    {
        var deadline = DateTime.UtcNow + s_wait;
        DumpWorldResult? last = null;
        while (DateTime.UtcNow < deadline)
        {
            last = await client.AskAsync<DumpWorld, DumpWorldResult>(DumpWorld.MessageType, new DumpWorld { Guid = id.ToString() });
            if (condition(last))
            {
                return last;
            }
            await Task.Delay(50);
        }
        throw new TimeoutException($"{s_wait.TotalSeconds} 秒以内に条件を満たさなかった: {what}（{id}。最後の答え: {last?.Components?.ToJsonString()}）");
    }
}

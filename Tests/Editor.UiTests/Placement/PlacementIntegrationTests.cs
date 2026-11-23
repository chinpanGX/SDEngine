using System.Globalization;
using System.Numerics;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Placement;

// FR-PLC-02 の受け入れ条件 1、2、3、4（L2。GPU と Debug Layer を有効にした本物の Runtime.exe。D-TST-10）。
// test_placement（y = 0 の床、箱）に、固定のカメラで、指定した画素へのドロップ相当のメッセージ（ランタイムのテスト用の入口。
// 実際のドラッグとマウスは使わない）を送り、置かれたルートの位置を、CPU で計算した交点と比べる。
public sealed class PlacementIntegrationTests
{
    private const int Width = 800;
    private const int Height = 600;
    private const float FovY = MathF.PI / 3f;
    private const string ModelGuid = "b4a11e10000000000000000000000001";
    private const string TestInputHookVariable = "SDENGINE_TEST_INPUT_HOOK";
    private const uint TestInputCopyDataId = 0x49544453;

    private static readonly TimeSpan s_connectedWithin = TimeSpan.FromSeconds(60);
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    // Scene View のカメラ: (0, 5, -6) から、20 度下を見る。注視点までの距離は 10。
    private static readonly Vector3 s_eye = new(0, 5, -6);
    private static readonly float s_pitch = 20f * MathF.PI / 180f;
    private const float PivotDistance = 10f;

    private static Vector3 Rotate(Vector3 cameraSpace) =>
        new(cameraSpace.X, (cameraSpace.Y * MathF.Cos(s_pitch)) - (cameraSpace.Z * MathF.Sin(s_pitch)), (cameraSpace.Y * MathF.Sin(s_pitch)) + (cameraSpace.Z * MathF.Cos(s_pitch)));

    // 画素の中心を通る光線の向き（ワールド）。
    private static Vector3 RayOf(int x, int y)
    {
        var half = MathF.Tan(FovY / 2f);
        var ndcX = (((x + 0.5f) / Width) * 2f) - 1f;
        var ndcY = 1f - (((y + 0.5f) / Height) * 2f);
        return Vector3.Normalize(Rotate(new Vector3(ndcX * half * Width / Height, ndcY * half, 1f)));
    }

    // ワールドの点が写る画素。
    private static (int X, int Y) PixelOf(Vector3 world)
    {
        var offset = world - s_eye;
        var cameraY = (offset.Y * MathF.Cos(s_pitch)) + (offset.Z * MathF.Sin(s_pitch));
        var cameraZ = (-offset.Y * MathF.Sin(s_pitch)) + (offset.Z * MathF.Cos(s_pitch));
        var half = MathF.Tan(FovY / 2f);
        var ndcX = offset.X / cameraZ / (half * Width / Height);
        var ndcY = cameraY / cameraZ / half;
        return ((int)MathF.Floor((ndcX * 0.5f + 0.5f) * Width), (int)MathF.Floor((0.5f - (ndcY * 0.5f)) * Height));
    }

    // 画素の光線と、水平な面 y = height の交点（CPU の正解）。
    private static Vector3 IntersectPlane(int x, int y, float height)
    {
        var ray = RayOf(x, y);
        return s_eye + (ray * ((height - s_eye.Y) / ray.Y));
    }

    [GpuDesktopFact]
    public async Task DroppingAModel_PlacesItOnTheSurfaceUnderTheCursor_AndAtThePivotDistanceInTheAir()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        new SceneSerializer(schema).Load(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "test_placement.scene"), scene);
        var baseline = scene.EntityCount;

        // 一時のプロジェクト: Assets/Models/ に落とすモデル（Tests/Data/Placement/）を写す。
        using var project = TempFolder.Create();
        var models = Path.Combine(project.Path, "Assets", "Models");
        Directory.CreateDirectory(models);
        foreach (var file in Directory.GetFiles(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Data", "Placement")))
        {
            File.Copy(file, Path.Combine(models, Path.GetFileName(file)));
        }
        var database = new AssetDatabase(project.Path);
        database.Refresh();

        var previous = Environment.GetEnvironmentVariable(TestInputHookVariable);
        Environment.SetEnvironmentVariable(TestInputHookVariable, "1");
        try
        {
            using var parent = TestParentWindow.Create();
            using var manager = RuntimeConnectionManager.CreateForRealRuntime(
                RuntimeExe.Path, ["--debug-layer", "--test-mode", "--project-dir", project.Path]);
            using var session = new SyncSession(manager.Channel, scene, schema, null, TimeProvider.System, new SyncSessionOptions());
            manager.AttachSync(session);
            using var client = new RuntimeQueryClient(manager.Channel);
            using var router = new RuntimeEventRouter(manager.Channel);
            using var queries = new RuntimeQueryService(manager.Channel);
            var undo = new UndoStack();
            var warnings = new List<string>();
            new ModelDropPlacer(
                scene,
                new SelectionService(),
                undo,
                schema,
                queries,
                guid => AssetGuid.TryParse(guid, out var parsed) && database.TryGetPath(parsed, out var path) ? path : null,
                database.GetSubAssets,
                () => manager.State == ConnectionState.Connected,
                warnings.Add).Attach(router);
            manager.Start();
            await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);

            client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach
            {
                ParentHwnd = parent.Handle.ToInt64(),
                Width = Width,
                Height = Height,
                Dpi = 96,
            });
            await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, s_wait);
            var forward = Rotate(Vector3.UnitZ);
            client.Send(EnvelopeKind.Command, SetViewCamera.MessageType, new SetViewCamera
            {
                Position = ViewCameraState.WriteVector3(s_eye),
                Rotation = ViewCameraState.WriteQuaternion(new Quaternion(MathF.Sin(s_pitch / 2f), 0, 0, MathF.Cos(s_pitch / 2f))),
                Speed = 2f,
                Distance = PivotDistance,
            });
            var child = NativeWindows.FindChild(parent.Handle, "SDEngine.Window");
            Assert.NotEqual(IntPtr.Zero, child);

            // 床の上、箱の上、何も無い所（空）の画素。
            var floor = PixelOf(new Vector3(-3, 0, 1));
            var boxTop = PixelOf(new Vector3(2, 2, 0));
            var sky = (X: 400, Y: 20);
            var expectedFloor = IntersectPlane(floor.X, floor.Y, 0f);
            var expectedBoxTop = IntersectPlane(boxTop.X, boxTop.Y, 2f);

            // シーンが届いて描かれるまで、深度の PickAt で待つ。
            await WaitForDepthHitAsync(client, floor);

            // 受け入れ条件 3: 深度から戻した位置の誤差（近い面と遠い面）。箱の上のほうが近い。
            foreach (var (name, pixel, expected) in new[] { ("近い面（箱の上）", boxTop, expectedBoxTop), ("遠い面（床）", floor, expectedFloor) })
            {
                var pick = await client.AskAsync<PickAt, PickAtResult>(PickAt.MessageType, new PickAt { ViewId = 0, X = pixel.X, Y = pixel.Y, Mode = PickMode.Depth });
                Assert.True(pick.Hit);
                var error = Vector3.Distance(ViewCameraState.ReadVector3(pick.Position)!.Value, expected);
                TestLog.Write(string.Create(CultureInfo.InvariantCulture, $"[MEASURE] FR-PLC-02 Reverse-Z の誤差 {name}: カメラから {Vector3.Distance(s_eye, expected):F2} m で {error:E2} m"));
            }

            // 受け入れ条件 1、2: ドロップ相当のメッセージ（OLE のドロップを受けたのと同じ経路）で置き、ルートの位置を調べる。
            var onFloor = await DropAsync(scene, child, floor, baseline, warnings);
            Assert.True(Vector3.Distance(Position(scene, onFloor), expectedFloor) <= 1e-3f, $"床: {Position(scene, onFloor)} と {expectedFloor}");
            var onBox = await DropAsync(scene, child, boxTop, baseline + 1, warnings);
            Assert.True(Vector3.Distance(Position(scene, onBox), expectedBoxTop) <= 1e-3f, $"箱の上: {Position(scene, onBox)} と {expectedBoxTop}");
            var inAir = await DropAsync(scene, child, sky, baseline + 2, warnings);
            // 何も無い所は、注視点までの距離（カメラから 10 m）に置く。差が 1e-5 以内。
            Assert.True(Math.Abs(Vector3.Distance(Position(scene, inAir), s_eye) - PivotDistance) <= 1e-5f, $"空: {Position(scene, inAir)}");
            Assert.True(Vector3.Distance(Position(scene, inAir), s_eye + (RayOf(sky.X, sky.Y) * PivotDistance)) <= 1e-3f);
            _ = forward;

            // 補助: 置いたものは Undo 1 回で消える（3 回の置きは別々）。
            undo.Undo();
            Assert.Equal(baseline + 2, scene.EntityCount);

            // Debug Layer のエラーが 0。
            await Task.Delay(500);
            Assert.All(client.Events<Stats>(Stats.MessageType), s => Assert.Equal(0, s.DebugLayerErrorCount));
            Assert.Empty(warnings);
        }
        finally
        {
            Environment.SetEnvironmentVariable(TestInputHookVariable, previous);
        }
    }

    private static Vector3 Position(SceneDocument scene, EntityId id) =>
        new TransformView(scene.Find(id)!.FindComponent(TransformView.TypeName)!).LocalPosition;

    // 指定した画素へのドロップを起こし、シーンのエンティティが expectedCountBefore から 1 つ（モデルの 1 ノード）増えたら、その ID を返す。
    private static async Task<EntityId> DropAsync(SceneDocument scene, IntPtr child, (int X, int Y) pixel, int expectedCountBefore, List<string> warnings)
    {
        Assert.Equal(expectedCountBefore, scene.EntityCount);
        var existing = scene.Entities().Select(entity => entity.Id).ToHashSet();
        Assert.True(NativeWindows.SendCopyData(child, TestInputCopyDataId, $"drop {ModelGuid} {pixel.X} {pixel.Y}"), "子ウィンドウがテスト用の入口を受け取らなかった");
        var deadline = DateTime.UtcNow + s_wait;
        while (scene.EntityCount == expectedCountBefore)
        {
            Assert.True(DateTime.UtcNow < deadline, $"ドロップしたモデルが置かれなかった: {string.Join(" / ", warnings)}");
            await Task.Delay(20);
        }
        Assert.Equal(expectedCountBefore + 1, scene.EntityCount);
        return scene.Entities().Select(entity => entity.Id).Single(id => !existing.Contains(id));
    }

    private static async Task WaitForDepthHitAsync(RuntimeQueryClient client, (int X, int Y) pixel)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (true)
        {
            var result = await client.AskAsync<PickAt, PickAtResult>(PickAt.MessageType, new PickAt { ViewId = 0, X = pixel.X, Y = pixel.Y, Mode = PickMode.Depth });
            if (result.Hit)
            {
                return;
            }
            Assert.True(DateTime.UtcNow < deadline, "床が深度に写らなかった");
            await Task.Delay(100);
        }
    }
}

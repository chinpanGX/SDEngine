using System.Numerics;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.SceneView;
using Xunit;

namespace SDEngine.Editor.Tests.Placement;

/// <summary>作成物の注視点への配置（接続中、停止中、一度も受け取っていない、親の下）。</summary>
public sealed class PlacementServiceTests
{
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    private sealed record Rig(
        CreateMenuViewModel Menu, SceneDocument Document, UndoStack Stack, FakeRuntimeChannel Channel, ViewCameraState Camera);

    private static Rig Make(string tree = "Root(A)")
    {
        var (document, _) = TestScenes.Tree(tree);
        var channel = new FakeRuntimeChannel(connected: true);
        var camera = new ViewCameraState();
        camera.Attach(new RuntimeEventRouter(channel));
        var stack = new UndoStack();
        var menu = new CreateMenuViewModel(document, new SelectionService(), stack, Schema, new PlacementService(camera));
        return new Rig(menu, document, stack, channel, camera);
    }

    private static void Pivot(Rig rig, Vector3 pivot)
    {
        rig.Channel.RaiseMessage(ViewCameraStateTests.Event(pivot, ViewCameraStateTests.Yaw(30), distance: 5, speed: 5));
    }

    private static TransformView Transform(SceneDocument document, EntityId id)
    {
        return new TransformView(document.Find(id)!.Components.Single(c => c.TypeName == TransformView.TypeName));
    }

    private static void AssertNear(Vector3 expected, Vector3 actual, float tolerance = 1e-4f)
    {
        Assert.True(Vector3.Distance(expected, actual) <= tolerance, $"期待 {expected}、実際 {actual}");
    }

    [Fact]
    public void WhileConnectedAnEntityIsCreatedAtThePivotOfTheLastViewCamera()  // 接続中
    {
        var rig = Make();
        Pivot(rig, new Vector3(1, 2, 3));
        Pivot(rig, new Vector3(4, -5, 6));

        var id = rig.Menu.Create(EntityTemplates.Get("Cube"), null);

        Assert.Equal(new Vector3(4, -5, 6), Transform(rig.Document, id).LocalPosition);
    }

    [Fact]
    public void EveryMenuItemIsCreatedAtThePivot()
    {
        var rig = Make();
        Pivot(rig, new Vector3(7, 8, 9));

        // UI の項目は注視点に置かない（EntityCreatorTests で見る）。
        foreach (var template in EntityTemplates.All.Where(template => !template.IsUi))
        {
            var id = rig.Menu.Create(template, null);
            Assert.Equal(new Vector3(7, 8, 9), Transform(rig.Document, id).LocalPosition);
        }
    }

    [Fact]
    public void WhileDisconnectedAnEntityIsCreatedAtTheLastPivotReceived()  // 停止中
    {
        var rig = Make();
        Pivot(rig, new Vector3(1, 2, 3));
        rig.Channel.RaiseDisconnected();

        var id = rig.Menu.Create(EntityTemplates.Get("Sphere"), null);

        Assert.Equal(new Vector3(1, 2, 3), Transform(rig.Document, id).LocalPosition);
    }

    [Fact]
    public void WithoutAnyViewCameraAnEntityIsCreatedAtTheOrigin()  // 一度も受け取っていない
    {
        var rig = Make();
        rig.Channel.RaiseDisconnected();

        var id = rig.Menu.Create(EntityTemplates.Get("Plane"), null);

        Assert.Equal(Vector3.Zero, Transform(rig.Document, id).LocalPosition);
    }

    [Fact]
    public void ACameraOfAnotherViewIsNotUsed()
    {
        var rig = Make();
        rig.Channel.RaiseMessage(CameraOf(viewId: 1, new Vector3(9, 9, 9)));

        var id = rig.Menu.Create(EntityTemplates.Get("Cube"), null);

        Assert.Equal(Vector3.Zero, Transform(rig.Document, id).LocalPosition);
    }

    [Fact]
    public void AChildHasTheWorldPositionOfThePivotUnderARotatedAndScaledParent()  // 親の下
    {
        var rig = Make();
        var parent = rig.Document.Roots[0];
        var parentTransform = ComponentData.CreateDefault(Schema, TransformView.TypeName);
        rig.Document.AddComponent(parent, parentTransform);
        _ = new TransformView(parentTransform)
        {
            LocalPosition = new Vector3(10, 0, -4),
            LocalRotation = Quaternion.CreateFromYawPitchRoll(0.7f, 0.3f, -0.2f),
            LocalScale = new Vector3(2, 3, 0.5f),
        };
        Pivot(rig, new Vector3(1, 2, 3));

        var id = rig.Menu.Create(EntityTemplates.Get("Cube"), parent);

        AssertNear(new Vector3(1, 2, 3), WorldPosition(rig.Document, id));
        Assert.NotEqual(new Vector3(1, 2, 3), Transform(rig.Document, id).LocalPosition);
    }

    [Fact]
    public void AGrandchildAlsoGetsTheWorldPositionOfThePivot()
    {
        var rig = Make("Root(A(B))");
        var document = rig.Document;
        var ids = document.Roots;
        var a = document.Children(ids[0]).Single();
        foreach (var (id, position, scale) in new[] { (ids[0], new Vector3(1, 1, 1), 2f), (a, new Vector3(0, 5, 0), 0.25f) })
        {
            var data = ComponentData.CreateDefault(Schema, TransformView.TypeName);
            document.AddComponent(id, data);
            _ = new TransformView(data)
            {
                LocalPosition = position,
                LocalRotation = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, 1.1f),
                LocalScale = new Vector3(scale),
            };
        }
        var b = document.Children(a).Single();
        Pivot(rig, new Vector3(-3, 2, 8));

        var created = rig.Menu.Create(EntityTemplates.Get("Camera"), b);

        AssertNear(new Vector3(-3, 2, 8), WorldPosition(document, created));
    }

    [Fact]
    public void AParentWithANonUnitRotationStillPutsTheChildAtThePivot()
    {
        var rig = Make("Root(A)");
        var document = rig.Document;
        var root = document.Roots[0];
        var data = ComponentData.CreateDefault(Schema, TransformView.TypeName);
        document.AddComponent(root, data);
        var q = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, 1.1f);
        _ = new TransformView(data)
        {
            LocalPosition = new Vector3(1, 1, 1),
            LocalRotation = new Quaternion(q.X * 3, q.Y * 3, q.Z * 3, q.W * 3),
            LocalScale = new Vector3(2f),
        };
        Pivot(rig, new Vector3(-3, 2, 8));

        var created = rig.Menu.Create(EntityTemplates.Get("Camera"), document.Children(root).Single());

        AssertNear(new Vector3(-3, 2, 8), WorldPosition(document, created));
    }

    [Fact]
    public void AParentWithoutATransformCountsAsIdentity()
    {
        var rig = Make();
        Pivot(rig, new Vector3(1, 2, 3));

        var id = rig.Menu.Create(EntityTemplates.Get("Cube"), rig.Document.Roots[0]);

        Assert.Equal(new Vector3(1, 2, 3), Transform(rig.Document, id).LocalPosition);
    }

    [Fact]
    public void UndoAndRedoKeepThePositionOfTheCreation()
    {
        var rig = Make();
        Pivot(rig, new Vector3(1, 2, 3));
        var id = rig.Menu.Create(EntityTemplates.Get("Cube"), null);
        Pivot(rig, new Vector3(50, 50, 50));

        rig.Stack.Undo();
        Assert.False(rig.Document.Contains(id));
        rig.Stack.Redo();

        Assert.Equal(new Vector3(1, 2, 3), Transform(rig.Document, id).LocalPosition);
    }

    private static Envelope CameraOf(int viewId, Vector3 pivot)
    {
        return Envelope.Create(
            EnvelopeKind.Event,
            ViewCamera.MessageType,
            new ViewCamera
            {
                ViewId = viewId,
                Pivot = ViewCameraState.WriteVector3(pivot),
                Rotation = ViewCameraState.WriteQuaternion(Quaternion.Identity),
                Distance = 5,
                Speed = 5,
            });
    }

    private static Quaternion Normalized(Quaternion q) => q.LengthSquared() > 0 ? Quaternion.Normalize(q) : Quaternion.Identity;

    private static Vector3 WorldPosition(SceneDocument document, EntityId id)
    {
        var world = Matrix4x4.Identity;
        for (EntityId? current = id; current is { } entity; current = document.Find(entity)!.Parent)
        {
            var data = document.Find(entity)!.Components.SingleOrDefault(c => c.TypeName == TransformView.TypeName);
            if (data is null)
            {
                continue;
            }
            var view = new TransformView(data);
            var local = Matrix4x4.CreateScale(view.LocalScale)
                * Matrix4x4.CreateFromQuaternion(Normalized(view.LocalRotation))
                * Matrix4x4.CreateTranslation(view.LocalPosition);
            world *= local;
        }
        return world.Translation;
    }
}

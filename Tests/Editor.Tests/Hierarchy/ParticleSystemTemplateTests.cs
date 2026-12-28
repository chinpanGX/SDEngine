using System.Numerics;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.SceneView;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>作成メニューの Visual Effects > Particle System。</summary>
public sealed class ParticleSystemTemplateTests
{
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void Item_CreatesAParticleSystemFacingUp_AndOneUndoRemovesIt(bool hasPivot)
    {
        var (document, _) = TestScenes.Tree("Root(A)");
        var stack = new UndoStack();
        PlacementService? placement = null;
        if (hasPivot)
        {
            var channel = new FakeRuntimeChannel(connected: true);
            var camera = new ViewCameraState();
            camera.Attach(new RuntimeEventRouter(channel));
            placement = new PlacementService(camera);
            channel.RaiseMessage(ViewCameraStateTests.Event(new Vector3(1, 2, 3), ViewCameraStateTests.Yaw(30), distance: 5, speed: 5));
        }
        var menu = new CreateMenuViewModel(document, new SelectionService(), stack, Schema, placement);
        var before = document.EntityCount;

        menu.Items.Single(item => item.Header == "Visual Effects").Children.Single(item => item.Header == "Particle System").Command!.Execute(null);

        var created = document.Find(document.Roots[^1])!;
        Assert.Equal("Particle System", document.EntityInfo(created.Id).Name);
        Assert.Equal(["EntityInfo", "Transform", "ParticleSystem", "ParticleSystemRenderer"], created.Components.Select(component => component.TypeName));
        Assert.Equal(BuiltinAssets.DefaultParticleMaterial.ToJson().ToJsonString(), created.FindComponent("ParticleSystemRenderer")!.Get("material")!.ToJsonString());
        Assert.Equal("Cone", created.FindComponent("ParticleSystem")!.Get("shapeType")!.GetValue<string>());

        var transform = new TransformView(created.FindComponent(TransformView.TypeName)!);
        // 粒の出る向き（ローカルの +Z）が、上を向く。
        Assert.True(Vector3.Distance(Vector3.UnitY, Vector3.Transform(Vector3.UnitZ, transform.LocalRotation)) < 1e-5f);
        Assert.True(Vector3.Distance(Vector3.UnitX, Vector3.Transform(Vector3.UnitX, transform.LocalRotation)) < 1e-5f);
        Assert.Equal(Vector3.One, transform.LocalScale);
        Assert.Equal(hasPivot ? new Vector3(1, 2, 3) : Vector3.Zero, transform.LocalPosition);

        stack.Undo();
        Assert.Equal(before, document.EntityCount);
        Assert.Null(document.Find(created.Id));
    }
}

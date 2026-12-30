using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using Xunit;

namespace SDEngine.Editor.Tests;

// Rect Transform の親の四角の大きさ: 根の Canvas は画面 ÷ 倍率、途中の親は式で求める。
public class UiParentSizeTests
{
    private static readonly Vector2 Screen = new(1000, 1000);

    private static ComponentData ScaleWithScreenSize()
    {
        return RectTransformFixture.Component(
            "CanvasScaler", ("uiScaleMode", JsonValue.Create("ScaleWithScreenSize")),
            ("referenceResolution", RectTransformFixture.Vec(800, 600)), ("matchWidthOrHeight", JsonValue.Create(0.0)));
    }

    private static (SceneDocument Scene, EntityData Canvas) SceneWithCanvas(params ComponentData[] extra)
    {
        var scene = new SceneDocument();
        return (scene, scene.AddUi("Canvas", null, [RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"), .. extra]));
    }

    [Fact]
    public void RootCanvasUsesScreenOverScale()
    {
        var (scene, canvas) = SceneWithCanvas(ScaleWithScreenSize());
        var child = scene.AddUi("Child", canvas.Id, RectTransformFixture.Rect());

        Assert.True(UiParentSize.IsRootCanvas(scene, canvas.Id));
        Assert.False(UiParentSize.IsRootCanvas(scene, child.Id));
        var size = UiParentSize.Compute(scene, child.Id, Screen);
        Assert.Equal(800, size.X, 0.01f);
        Assert.Equal(800, size.Y, 0.01f);
    }

    [Theory]
    [InlineData("none")]
    [InlineData("disabled")]
    [InlineData("constant")]
    public void ScalerOffMeansScaleOne(string kind)
    {
        var scaler = ScaleWithScreenSize();
        if (kind == "disabled")
        {
            scaler.Set("enabled", JsonValue.Create(false));
        }
        else if (kind == "constant")
        {
            scaler.Set("uiScaleMode", JsonValue.Create("ConstantPixelSize"));
        }
        var (scene, canvas) = kind == "none" ? SceneWithCanvas() : SceneWithCanvas(scaler);
        var child = scene.AddUi("Child", canvas.Id, RectTransformFixture.Rect());

        Assert.Equal(new Vector2(1000, 1000), UiParentSize.Compute(scene, child.Id, Screen));
    }

    [Fact]
    public void NestedCanvasIsAnOrdinaryRect()
    {
        var (scene, canvas) = SceneWithCanvas(ScaleWithScreenSize());
        var nested = scene.AddUi(
            "Nested", canvas.Id, RectTransformFixture.Rect(sizeDelta: new Vector2(200, 100)), RectTransformFixture.Component("Canvas"));
        var child = scene.AddUi("Child", nested.Id, RectTransformFixture.Rect());

        Assert.False(UiParentSize.IsRootCanvas(scene, nested.Id));
        var size = UiParentSize.Compute(scene, child.Id, Screen);
        Assert.Equal(200, size.X, 0.01f);
        Assert.Equal(100, size.Y, 0.01f);
    }

    [Fact]
    public void NestedParentsAreFollowed()
    {
        var (scene, canvas) = SceneWithCanvas(ScaleWithScreenSize());
        var parent = scene.AddUi(
            "Parent", canvas.Id,
            RectTransformFixture.Rect(anchorMin: Vector2.Zero, anchorMax: Vector2.One, sizeDelta: new Vector2(-100, -200)));
        var child = scene.AddUi("Child", parent.Id, RectTransformFixture.Rect());

        var size = UiParentSize.Compute(scene, child.Id, Screen);
        Assert.Equal(700, size.X, 0.01f);
        Assert.Equal(600, size.Y, 0.01f);
    }

    [Fact]
    public void ParentWithoutRectTransformIsZero()
    {
        var (scene, canvas) = SceneWithCanvas(ScaleWithScreenSize());
        var parent = scene.AddUi("Parent", canvas.Id);
        var child = scene.AddUi("Child", parent.Id, RectTransformFixture.Rect());

        Assert.Equal(Vector2.Zero, UiParentSize.Compute(scene, child.Id, Screen));
    }

    [Fact]
    public void NoCanvasIsZero()
    {
        var scene = new SceneDocument();
        var entity = scene.AddUi("Lonely", null, RectTransformFixture.Rect());

        Assert.False(UiParentSize.IsRootCanvas(scene, entity.Id));
        Assert.Equal(Vector2.Zero, UiParentSize.Compute(scene, entity.Id, Screen));
    }

    [Fact]
    public void ParentSizeOfWorldSpaceRoot()
    {
        // 画面 1920×1080 に基準 960×540 なので、画面の UI なら倍率は 2 になる。
        var scaler = RectTransformFixture.Component(
            "CanvasScaler", ("uiScaleMode", JsonValue.Create("ScaleWithScreenSize")),
            ("referenceResolution", RectTransformFixture.Vec(960, 540)), ("matchWidthOrHeight", JsonValue.Create(0.0)));
        var scene = new SceneDocument();
        var canvas = scene.AddUi(
            "Canvas", null, RectTransformFixture.Rect(sizeDelta: new Vector2(400, 200)),
            RectTransformFixture.Component("Canvas", ("renderMode", JsonValue.Create("WorldSpace"))), scaler);
        var child = scene.AddUi("Child", canvas.Id, RectTransformFixture.Rect());

        Assert.True(UiParentSize.IsWorldSpaceRoot(scene, canvas.Id));
        Assert.Equal(new Vector2(400, 200), UiParentSize.Compute(scene, child.Id, new Vector2(1920, 1080)));
    }
}

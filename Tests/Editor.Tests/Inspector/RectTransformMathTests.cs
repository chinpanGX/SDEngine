using System.Numerics;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Mathematics;
using Xunit;

namespace SDEngine.Editor.Tests;

// Rect Transform の式: アンカーや Pivot を変えても見た目の四角を保つこと、端からの距離との変換。
public class RectTransformMathTests
{
    private const float Tolerance = 0.01f;

    private static readonly Vector2 Parent = new(800, 600);
    private static readonly Vector2 Half = new(0.5f, 0.5f);

    // 四角の左下は (310, 270)、大きさは (200, 100)。
    private static readonly RectTransformValues V = new(Half, Half, Half, new Vector2(10, 20), new Vector2(200, 100));

    private static readonly RectTransformValues Stretched = Keep(V, "StretchStretch");

    private static AnchorPreset Preset(string key)
    {
        return AnchorPresets.All.Single(preset => preset.Key == key);
    }

    private static RectTransformValues Keep(RectTransformValues v, string key)
    {
        var preset = Preset(key);
        return RectTransformMath.WithAnchors(v, preset.Min, preset.Max, Parent);
    }

    private static void AssertNear(Vector2 expected, Vector2 actual)
    {
        Assert.Equal(expected.X, actual.X, Tolerance);
        Assert.Equal(expected.Y, actual.Y, Tolerance);
    }

    [Fact]
    public void TopLeftKeepsTheRect()
    {
        var result = Keep(V, "TopLeft");
        Assert.Equal(new Vector2(0, 1), result.AnchorMin);
        Assert.Equal(new Vector2(0, 1), result.AnchorMax);
        AssertNear(new Vector2(410, -280), result.AnchoredPosition);
        AssertNear(new Vector2(200, 100), result.SizeDelta);
    }

    [Fact]
    public void StretchKeepsTheRect()
    {
        AssertNear(new Vector2(10, 20), Stretched.AnchoredPosition);
        AssertNear(new Vector2(-600, -500), Stretched.SizeDelta);
    }

    [Fact]
    public void EveryPresetKeepsTheRect()
    {
        Assert.Equal(16, AnchorPresets.All.Count);
        foreach (var start in new[] { V, V with { Pivot = new Vector2(0, 1) } })
        {
            foreach (var preset in AnchorPresets.All)
            {
                var result = RectTransformMath.WithAnchors(start, preset.Min, preset.Max, Parent);
                AssertNear(RectTransformMath.Min(start, Parent), RectTransformMath.Min(result, Parent));
                AssertNear(RectTransformMath.Size(start, Parent), RectTransformMath.Size(result, Parent));
            }
        }
    }

    [Fact]
    public void AltAlignsToTheParentEdge()
    {
        var preset = Preset("TopLeft");
        var result = RectTransformMath.AlignToParent(V, preset.Min, preset.Max, Parent);
        AssertNear(new Vector2(100, -50), result.AnchoredPosition);
        AssertNear(new Vector2(200, 100), result.SizeDelta);
        AssertNear(new Vector2(0, 500), RectTransformMath.Min(result, Parent));
        AssertNear(new Vector2(200, 100), RectTransformMath.Size(result, Parent));
    }

    [Fact]
    public void AltStretchFillsTheParent()
    {
        var preset = Preset("StretchStretch");
        var result = RectTransformMath.AlignToParent(V, preset.Min, preset.Max, Parent);
        Assert.Equal(Vector2.Zero, result.AnchoredPosition);
        Assert.Equal(Vector2.Zero, result.SizeDelta);
        AssertNear(Parent, RectTransformMath.Size(result, Parent));
    }

    [Fact]
    public void AltAlignsEvenWhenTheAnchorsAreTheSame()
    {
        var result = RectTransformMath.AlignToParent(V, V.AnchorMin, V.AnchorMax, Parent);
        AssertNear(Vector2.Zero, result.AnchoredPosition);
        AssertNear(new Vector2(200, 100), result.SizeDelta);
    }

    [Fact]
    public void OffsetsOfStretchedRect()
    {
        var offsets = RectTransformMath.Offsets(Stretched);
        Assert.Equal(310, offsets.Left, Tolerance);
        Assert.Equal(290, offsets.Right, Tolerance);
        Assert.Equal(230, offsets.Top, Tolerance);
        Assert.Equal(270, offsets.Bottom, Tolerance);
    }

    [Fact]
    public void EditingEachOffset()
    {
        var offsets = RectTransformMath.Offsets(Stretched);

        var left = RectTransformMath.WithOffsets(Stretched, offsets with { Left = 300 });
        Assert.Equal(5, left.AnchoredPosition.X, Tolerance);
        Assert.Equal(-590, left.SizeDelta.X, Tolerance);

        var right = RectTransformMath.WithOffsets(Stretched, offsets with { Right = 280 });
        Assert.Equal(15, right.AnchoredPosition.X, Tolerance);
        Assert.Equal(-590, right.SizeDelta.X, Tolerance);

        var top = RectTransformMath.WithOffsets(Stretched, offsets with { Top = 220 });
        Assert.Equal(25, top.AnchoredPosition.Y, Tolerance);
        Assert.Equal(-490, top.SizeDelta.Y, Tolerance);

        var bottom = RectTransformMath.WithOffsets(Stretched, offsets with { Bottom = 260 });
        Assert.Equal(15, bottom.AnchoredPosition.Y, Tolerance);
        Assert.Equal(-490, bottom.SizeDelta.Y, Tolerance);
    }

    [Fact]
    public void PivotKeepsTheRect()
    {
        var result = RectTransformMath.WithPivot(V, new Vector2(0, 1), Parent, Quaternion.Identity, Vector3.One);
        Assert.Equal(new Vector2(0, 1), result.Pivot);
        AssertNear(new Vector2(-90, 70), result.AnchoredPosition);
        AssertNear(RectTransformMath.Min(V, Parent), RectTransformMath.Min(result, Parent));
    }

    [Fact]
    public void PivotOnStretchedAxis()
    {
        var result = RectTransformMath.WithPivot(Stretched, new Vector2(0, 0.5f), Parent, Quaternion.Identity, Vector3.One);
        Assert.Equal(310, result.AnchoredPosition.X, Tolerance);
        Assert.Equal(20, result.AnchoredPosition.Y, Tolerance);
    }

    [Fact]
    public void PivotUsesRotationAndScale()
    {
        var rotation = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, MathF.PI / 2);
        var result = RectTransformMath.WithPivot(V, new Vector2(1, 0.5f), Parent, rotation, new Vector3(2, 2, 2));
        AssertNear(new Vector2(10, 220), result.AnchoredPosition);
    }

    [Fact]
    public void UntouchedAxisIsBitwiseSame()
    {
        var start = V with { AnchoredPosition = new Vector2(10, 0.1f) };
        var result = Keep(start, "MiddleStretch");
        Assert.NotEqual(start.SizeDelta.X, result.SizeDelta.X);
        Assert.Equal(BitConverter.SingleToInt32Bits(start.AnchorMin.Y), BitConverter.SingleToInt32Bits(result.AnchorMin.Y));
        Assert.Equal(BitConverter.SingleToInt32Bits(start.AnchorMax.Y), BitConverter.SingleToInt32Bits(result.AnchorMax.Y));
        Assert.Equal(BitConverter.SingleToInt32Bits(start.AnchoredPosition.Y), BitConverter.SingleToInt32Bits(result.AnchoredPosition.Y));
        Assert.Equal(BitConverter.SingleToInt32Bits(start.SizeDelta.Y), BitConverter.SingleToInt32Bits(result.SizeDelta.Y));
    }

    [Fact]
    public void ZeroSizedParentStaysFinite()
    {
        Assert.Equal(16, AnchorPresets.All.Count);
        foreach (var preset in AnchorPresets.All)
        {
            var result = RectTransformMath.WithAnchors(V, preset.Min, preset.Max, Vector2.Zero);
            Assert.True(float.IsFinite(result.AnchoredPosition.X) && float.IsFinite(result.AnchoredPosition.Y));
            Assert.True(float.IsFinite(result.SizeDelta.X) && float.IsFinite(result.SizeDelta.Y));
            AssertNear(RectTransformMath.Min(V, Vector2.Zero), RectTransformMath.Min(result, Vector2.Zero));
            AssertNear(RectTransformMath.Size(V, Vector2.Zero), RectTransformMath.Size(result, Vector2.Zero));
        }
    }

    [Fact]
    public void CanvasScaleMatches()
    {
        var screen = new Vector2(1000, 1000);
        var reference = new Vector2(800, 600);
        Assert.Equal(1.25f, RectTransformMath.CanvasScale(screen, reference, 0), 1e-4f);
        Assert.Equal(1.6667f, RectTransformMath.CanvasScale(screen, reference, 1), 1e-4f);
        Assert.Equal(1.25f, RectTransformMath.CanvasScale(screen, reference, float.NaN), 1e-4f);
        Assert.Equal(1.6667f, RectTransformMath.CanvasScale(screen, reference, 5), 1e-4f);
        Assert.Equal(1f, RectTransformMath.CanvasScale(screen, Vector2.Zero, 0));
        Assert.Equal(1f, RectTransformMath.CanvasScale(new Vector2(0, 1000), reference, 0));
        Assert.Equal(1f, RectTransformMath.CanvasScale(new Vector2(float.NaN, 1000), reference, 0));
    }
}

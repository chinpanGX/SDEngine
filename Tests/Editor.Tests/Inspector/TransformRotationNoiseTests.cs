using System.Numerics;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Mathematics;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>Rotation の欄は、クォータニオンから戻したときの丸め誤差（ほぼ 0 の角）を 0 と見せる。</summary>
public sealed class TransformRotationNoiseTests
{
    // Z の角が 0 のはずの回転。float の丸めで、戻した Z が 1e-6 度ほど残る。
    private static readonly Quaternion NoisyRotation = new(0.4082179f, -0.23456971f, 0.10938165f, 0.87542605f);

    [Fact]
    public void RoundingNoiseShowsZero()
    {
        // 前提: 戻しただけの角には、0 でない誤差が残っている。
        Assert.NotEqual(0f, EulerAngles.FromQuaternion(NoisyRotation).Z);
        var data = new ComponentData(TransformEditorViewModel.TypeName);
        var view = new TransformView(data) { LocalRotation = NoisyRotation };
        using var model = new TransformEditorViewModel(data, null);

        Assert.Equal(0f, model.Rotation.Z.Value);
        Assert.Equal("0", NumberText.Format(model.Rotation.Z.Value));
        Assert.True(MathF.Abs(model.Rotation.X.Value) > 1f);
        Assert.True(MathF.Abs(model.Rotation.Y.Value) > 1f);
        // 見せるだけでは、データの回転を書き換えない。
        Assert.Equal(NoisyRotation, view.LocalRotation);
    }

    [Fact]
    public void AngleAboveThresholdIsKept()
    {
        var data = new ComponentData(TransformEditorViewModel.TypeName);
        _ = new TransformView(data) { LocalRotation = EulerAngles.ToQuaternion(new Vector3(0f, 0f, 0.01f)) };
        using var model = new TransformEditorViewModel(data, null);

        Assert.InRange(model.Rotation.Z.Value, 0.009f, 0.011f);
    }

    [Fact]
    public void TypedSmallAngleIsKept()
    {
        var data = new ComponentData(TransformEditorViewModel.TypeName);
        _ = new TransformView(data) { LocalRotation = Quaternion.Identity };
        using var model = new TransformEditorViewModel(data, null);

        model.Rotation.Z.Commit(0.00005f);

        Assert.Equal(0.00005f, model.Rotation.Z.Value);
    }
}

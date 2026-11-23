using System.Numerics;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.SceneView;

// FR-SV-03: ランタイムが報告した最後のカメラ（ViewCamera）の記録。
public sealed class ViewCameraStateTests
{
    /// <summary>ヨー（度）だけの向き。+Y を軸にした回転で、前方は (sin ヨー, 0, cos ヨー)。</summary>
    internal static Quaternion Yaw(float degrees)
    {
        var half = degrees * MathF.PI / 360f;
        return new Quaternion(0, MathF.Sin(half), 0, MathF.Cos(half));
    }

    internal static Envelope Event(Vector3 pivot, Quaternion rotation, float distance, float speed)
    {
        return Envelope.Create(
            EnvelopeKind.Event,
            ViewCamera.MessageType,
            new ViewCamera
            {
                Pivot = ViewCameraState.WriteVector3(pivot),
                Rotation = ViewCameraState.WriteQuaternion(rotation),
                Distance = distance,
                Speed = speed,
            });
    }

    [Fact]
    public void LastCameraIsNullUntilAViewCameraArrives()
    {
        var state = new ViewCameraState();

        Assert.Null(state.LastCamera(SceneViewViewModel.SceneViewId));
    }

    [Fact]
    public void TheLastViewCameraIsKeptEvenAfterDisconnecting()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var state = new ViewCameraState();
        state.Attach(new RuntimeEventRouter(channel));

        channel.RaiseMessage(Event(new Vector3(1, 2, 3), Yaw(90), distance: 10, speed: 7));
        channel.RaiseMessage(Event(new Vector3(4, 5, 6), Yaw(0), distance: 2, speed: 3));
        channel.RaiseDisconnected();

        var camera = state.LastCamera(SceneViewViewModel.SceneViewId);
        Assert.NotNull(camera);
        Assert.Equal(new Vector3(4, 5, 6), camera.Pivot);
        Assert.Equal(2f, camera.Distance);
        Assert.Equal(3f, camera.Speed);
    }

    [Fact]
    public void PositionIsThePivotMovedBackAlongTheForwardByTheDistance()
    {
        // ヨー 90 度は +X を向く。注視点 (1, 2, 3) から 10 m 後ろ（-X 側）が、カメラの位置。
        var camera = new ViewCameraSnapshot(new Vector3(1, 2, 3), Yaw(90), 10f, 5f);

        Assert.Equal(1f, camera.Forward.X, 1e-5f);
        Assert.Equal(0f, camera.Forward.Y, 1e-5f);
        Assert.Equal(0f, camera.Forward.Z, 1e-5f);
        Assert.Equal(-9f, camera.Position.X, 1e-4f);
        Assert.Equal(2f, camera.Position.Y, 1e-4f);
        Assert.Equal(3f, camera.Position.Z, 1e-4f);
        Assert.Equal(90f, camera.YawDegrees, 1e-3f);
        Assert.Equal(0f, camera.PitchDegrees, 1e-3f);
    }

    [Fact]
    public void ARaisedPitchLooksUp()
    {
        // +X を軸にした回転は、左手系で、正の角度が下を向く。ピッチ +20 度（上を向く）は、-20 度の回転。
        var half = -20f * MathF.PI / 360f;
        var camera = new ViewCameraSnapshot(Vector3.Zero, new Quaternion(MathF.Sin(half), 0, 0, MathF.Cos(half)), 10f, 5f);

        Assert.Equal(20f, camera.PitchDegrees, 1e-3f);
        Assert.True(camera.Forward.Y > 0);
    }

    [Fact]
    public void AMalformedViewCameraIsIgnored()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var state = new ViewCameraState();
        state.Attach(new RuntimeEventRouter(channel));

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, ViewCamera.MessageType, new ViewCamera()));

        Assert.Null(state.LastCamera(SceneViewViewModel.SceneViewId));
    }
}

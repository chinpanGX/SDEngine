using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>ランタイムが報告した Scene View のカメラ（<c>ViewCamera</c>）。<paramref name="Rotation"/> は x, y, z, w のクォータニオン。</summary>
public sealed record ViewCameraSnapshot(Vector3 Pivot, Quaternion Rotation, float Distance, float Speed)
{
    /// <summary>カメラの前方（+Z を向きで回した向き）。ランタイムの回転の行列の 3 行目と同じ式。</summary>
    public Vector3 Forward => new(
        2 * ((Rotation.X * Rotation.Z) + (Rotation.Y * Rotation.W)),
        2 * ((Rotation.Y * Rotation.Z) - (Rotation.X * Rotation.W)),
        1 - (2 * ((Rotation.X * Rotation.X) + (Rotation.Y * Rotation.Y))));

    /// <summary>カメラの位置（注視点から、前方の逆へ、距離だけ離れたところ）。</summary>
    public Vector3 Position => Pivot - (Forward * Distance);

    /// <summary>ヨー（度）。0 で +Z を向き、増えると右（+X）を向く。</summary>
    public float YawDegrees => (float)(Math.Atan2(Forward.X, Forward.Z) * 180.0 / Math.PI);

    /// <summary>ピッチ（度）。増えると上を向く。</summary>
    public float PitchDegrees => (float)(Math.Asin(Math.Clamp(Forward.Y, -1f, 1f)) * 180.0 / Math.PI);
}

/// <summary>
/// <c>ViewCamera</c> イベントで届いたカメラ（注視点、向き、距離、速度）を、ビューごとに記録する（FR-SV-03）。接続が切れても値を持つ。
/// カメラを持つのはランタイムで、これは「最後に知った値」だけ。停止中のメニューからの作成（FR-PLC-01）の注視点と、
/// ランタイムを起動し直したあとの <c>SetViewCamera</c> の送り直し（D-EDT-21）が使う。カメラの記録は、この 1 つだけ。
/// </summary>
public sealed class ViewCameraState
{
    private readonly Dictionary<int, ViewCameraSnapshot> _last = [];

    /// <summary>記録を更新したとき（ビュー ID）。</summary>
    public event Action<int>? Changed;

    /// <summary><c>ViewCamera</c> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<ViewCamera>(Record);
    }

    /// <summary>最後に受け取ったカメラ。一度も受け取っていなければ null。</summary>
    public ViewCameraSnapshot? LastCamera(int viewId) => _last.TryGetValue(viewId, out var snapshot) ? snapshot : null;

    /// <summary><c>ViewCamera</c> を記録する。値の形が合わないイベントは捨てる。</summary>
    public void Record(ViewCamera message)
    {
        if (ReadVector3(message.Pivot) is not { } pivot || ReadQuaternion(message.Rotation) is not { } rotation)
        {
            return;
        }
        _last[message.ViewId] = new ViewCameraSnapshot(pivot, rotation, message.Distance, message.Speed);
        Changed?.Invoke(message.ViewId);
    }

    /// <summary>メッセージの 3 つの float（<c>[x, y, z]</c>）を読む。</summary>
    public static Vector3? ReadVector3(JsonNode? node)
    {
        return node is JsonArray { Count: 3 } array ? new Vector3((float)array[0]!, (float)array[1]!, (float)array[2]!) : null;
    }

    /// <summary>メッセージの 4 つの float（<c>[x, y, z, w]</c>）を読む。</summary>
    public static Quaternion? ReadQuaternion(JsonNode? node)
    {
        return node is JsonArray { Count: 4 } array
            ? new Quaternion((float)array[0]!, (float)array[1]!, (float)array[2]!, (float)array[3]!)
            : null;
    }

    public static JsonArray WriteVector3(Vector3 value) => [value.X, value.Y, value.Z];

    public static JsonArray WriteQuaternion(Quaternion value) => [value.X, value.Y, value.Z, value.W];
}

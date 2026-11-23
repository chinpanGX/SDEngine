using System.Numerics;

namespace SDEngine.Editor.Core.Mathematics;

/// <summary>
/// 太陽の向きと Directional Light の回転（Runtime/Scene/TimeOfDayMath.cpp の C# への移植。FR-TOD-02）。
/// 停止中に Sun Source の回転を書くのはエディタだけなので（21_通信と同期 3.4 節）、ランタイムと同じ式をここに持つ。
/// 式を変えるときは、両方と、Tests の共通の表（SunLightRotationTests.cs、TimeOfDayMathTests.cpp）を直す。
/// </summary>
public static class SunLightRotation
{
    /// <summary>-to_sun と +Y の内積の絶対値がこれを超えたら、上の基準を +Z にする（Core/Math.cpp の UP_SWITCH_DOT）。</summary>
    private const float UpSwitchDot = 0.9999f;

    /// <summary>太陽へ向かう単位ベクトル。</summary>
    public static Vector3 Direction(float time, float orbitTiltDegrees)
    {
        var phi = 2.0f * MathF.PI * (time - 0.25f);
        var tau = orbitTiltDegrees * MathF.PI / 180.0f;
        var sinPhi = MathF.Sin(phi);
        return new Vector3(MathF.Cos(phi), sinPhi * MathF.Cos(tau), -sinPhi * MathF.Sin(tau));
    }

    /// <summary>ワールドの回転。+Z が太陽と逆（光の進む向き）を向く。</summary>
    public static Quaternion WorldRotation(float time, float orbitTiltDegrees)
    {
        var forward = -Direction(time, orbitTiltDegrees);
        var length = forward.Length();
        var upDot = length > 0.0f ? forward.Y / length : 0.0f;
        var up = MathF.Abs(upDot) > UpSwitchDot ? new Vector3(0, 0, 1) : new Vector3(0, 1, 0);
        return Look(forward, up);
    }

    /// <summary>親のワールド回転を打ち消した、ローカルの回転（ランタイムの world × inverse(親)。System.Numerics の Concatenate は引数の順がその逆）。</summary>
    public static Quaternion LocalRotation(float time, float orbitTiltDegrees, Quaternion parentWorld)
    {
        return Quaternion.Normalize(Quaternion.Concatenate(Quaternion.Inverse(parentWorld), WorldRotation(time, orbitTiltDegrees)));
    }

    // MakeLookRotation（左手系、行ベクトル）。クォータニオンは DirectXMath の XMQuaternionRotationMatrix と同じ分岐で取る。
    private static Quaternion Look(Vector3 forward, Vector3 up)
    {
        var z = Vector3.Normalize(forward);
        var x = Vector3.Normalize(Vector3.Cross(up, z));
        var y = Vector3.Cross(z, x);
        float r00 = x.X, r01 = x.Y, r02 = x.Z;
        float r10 = y.X, r11 = y.Y, r12 = y.Z;
        float r20 = z.X, r21 = z.Y, r22 = z.Z;
        Quaternion q;
        if (r22 <= 0.0f)
        {
            var dif10 = r11 - r00;
            var omr22 = 1.0f - r22;
            if (dif10 <= 0.0f)
            {
                var four = omr22 - dif10;
                var inv = 0.5f / MathF.Sqrt(four);
                q = new Quaternion(four * inv, (r01 + r10) * inv, (r02 + r20) * inv, (r12 - r21) * inv);
            }
            else
            {
                var four = omr22 + dif10;
                var inv = 0.5f / MathF.Sqrt(four);
                q = new Quaternion((r01 + r10) * inv, four * inv, (r12 + r21) * inv, (r20 - r02) * inv);
            }
        }
        else
        {
            var sum10 = r11 + r00;
            var opr22 = 1.0f + r22;
            if (sum10 <= 0.0f)
            {
                var four = opr22 - sum10;
                var inv = 0.5f / MathF.Sqrt(four);
                q = new Quaternion((r02 + r20) * inv, (r12 + r21) * inv, four * inv, (r01 - r10) * inv);
            }
            else
            {
                var four = opr22 + sum10;
                var inv = 0.5f / MathF.Sqrt(four);
                q = new Quaternion((r12 - r21) * inv, (r20 - r02) * inv, (r01 - r10) * inv, four * inv);
            }
        }
        return Quaternion.Normalize(q);
    }
}

using System.Numerics;

namespace SDEngine.Editor.Core.Mathematics;

/// <summary>
/// クォータニオンとオイラー角（度）の変換。順序は Unity と同じ（Z、X、Y の順に回す。02_規約）。
/// 回転行列で書くと R = Ry · Rx · Rz、クォータニオンで書くと q = qY · qX · qZ。
/// </summary>
public static class EulerAngles
{
    // X が ±90 度に近い（ジンバルロック）と見なす、行列の要素の大きさ。
    private const float GimbalLimit = 0.999999f;

    /// <summary>オイラー角（度）から、単位クォータニオンを作る。</summary>
    public static Quaternion ToQuaternion(Vector3 degrees)
    {
        var x = AxisRotation(degrees.X, 1, 0, 0);
        var y = AxisRotation(degrees.Y, 0, 1, 0);
        var z = AxisRotation(degrees.Z, 0, 0, 1);
        return Quaternion.Normalize(Multiply(Multiply(y, x), z));
    }

    /// <summary>
    /// クォータニオンから、オイラー角（度）を求める。X は -90〜90、Y と Z は -180〜180。
    /// X が 90 を超える入力は、別の組（Y と Z を 180 回した角）になる。同じ回転を表す。
    /// </summary>
    public static Vector3 FromQuaternion(Quaternion rotation)
    {
        var q = Quaternion.Normalize(rotation);
        var (x, y, z, w) = (q.X, q.Y, q.Z, q.W);
        var r02 = 2 * ((x * z) + (y * w));
        var r10 = 2 * ((x * y) + (z * w));
        var r11 = 1 - (2 * ((x * x) + (z * z)));
        var r12 = 2 * ((y * z) - (x * w));
        var r20 = 2 * ((x * z) - (y * w));
        var r22 = 1 - (2 * ((x * x) + (y * y)));

        var sinX = Math.Clamp(-r12, -1f, 1f);
        var angleX = MathF.Asin(sinX);
        float angleY;
        float angleZ;
        if (MathF.Abs(sinX) < GimbalLimit)
        {
            angleY = MathF.Atan2(r02, r22);
            angleZ = MathF.Atan2(r10, r11);
        }
        else
        {
            // X が ±90 度だと、Y と Z が同じ軸を回す。Z を 0 にして、Y に寄せる。
            var r00 = 1 - (2 * ((y * y) + (z * z)));
            angleY = MathF.Atan2(-r20, r00);
            angleZ = 0;
        }
        const float ToDegrees = 180f / MathF.PI;
        return new Vector3(angleX * ToDegrees, angleY * ToDegrees, angleZ * ToDegrees);
    }

    private static Quaternion AxisRotation(float degrees, float x, float y, float z)
    {
        var half = degrees * MathF.PI / 360f;
        var sin = MathF.Sin(half);
        return new Quaternion(x * sin, y * sin, z * sin, MathF.Cos(half));
    }

    // ハミルトン積（a · b。回転行列の積 Ra · Rb と同じ並び）。
    private static Quaternion Multiply(Quaternion a, Quaternion b)
    {
        return new Quaternion(
            (a.W * b.X) + (a.X * b.W) + (a.Y * b.Z) - (a.Z * b.Y),
            (a.W * b.Y) - (a.X * b.Z) + (a.Y * b.W) + (a.Z * b.X),
            (a.W * b.Z) + (a.X * b.Y) - (a.Y * b.X) + (a.Z * b.W),
            (a.W * b.W) - (a.X * b.X) - (a.Y * b.Y) - (a.Z * b.Z));
    }
}

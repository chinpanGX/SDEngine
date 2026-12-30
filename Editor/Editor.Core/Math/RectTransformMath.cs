using System.Numerics;

namespace SDEngine.Editor.Core.Mathematics;

/// <summary>Rect Transform の 5 つの値。アンカーと Pivot は 0〜1、位置と大きさは Canvas の単位。</summary>
public readonly record struct RectTransformValues(
    Vector2 AnchorMin, Vector2 AnchorMax, Vector2 Pivot, Vector2 AnchoredPosition, Vector2 SizeDelta);

/// <summary>伸ばす軸で見せる、親の端から四角の端までの距離。内側が正。</summary>
public readonly record struct RectOffsets(float Left, float Right, float Top, float Bottom);

/// <summary>
/// Rect Transform の値の計算。項目の意味と結果の値を、Unity の Rect Transform に合わせる。parent は親の四角の大きさ。
/// 割り算を使わないので、親の大きさが 0 でも結果は有限になる。
/// </summary>
public static class RectTransformMath
{
    /// <summary>四角の大きさ。</summary>
    public static Vector2 Size(in RectTransformValues v, Vector2 parent)
    {
        return (v.AnchorMax - v.AnchorMin) * parent + v.SizeDelta;
    }

    /// <summary>四角の左下。親の左下から測る。</summary>
    public static Vector2 Min(in RectTransformValues v, Vector2 parent)
    {
        return PivotPosition(v, parent) - v.Pivot * Size(v, parent);
    }

    /// <summary>四角を保ったまま、アンカーを替える。</summary>
    public static RectTransformValues WithAnchors(in RectTransformValues v, Vector2 min, Vector2 max, Vector2 parent)
    {
        var size = Size(v, parent);
        var position = PivotPosition(v, parent);
        var sizeDelta = size - (max - min) * parent;
        var anchored = position - parent * (min + (max - min) * v.Pivot);
        // アンカーが変わらない軸は、元の値をそのまま残す。計算し直すと、丸めで値が動く。
        var keepX = min.X == v.AnchorMin.X && max.X == v.AnchorMax.X;
        var keepY = min.Y == v.AnchorMin.Y && max.Y == v.AnchorMax.Y;
        return v with
        {
            AnchorMin = min,
            AnchorMax = max,
            AnchoredPosition = new Vector2(keepX ? v.AnchoredPosition.X : anchored.X, keepY ? v.AnchoredPosition.Y : anchored.Y),
            SizeDelta = new Vector2(keepX ? v.SizeDelta.X : sizeDelta.X, keepY ? v.SizeDelta.Y : sizeDelta.Y),
        };
    }

    /// <summary>
    /// 四角を保ったまま、Pivot を替える。rotation と scale は、同じエンティティの Transform の値。
    /// Pivot は回転と拡大の中心なので、動かした分を回転と拡大に通してから位置に足す。
    /// </summary>
    public static RectTransformValues WithPivot(
        in RectTransformValues v, Vector2 pivot, Vector2 parent, Quaternion rotation, Vector3 scale)
    {
        var delta = pivot - v.Pivot;
        var moved = delta * Size(v, parent);
        var world = PivotMove(moved, rotation, scale);
        var anchored = v.AnchoredPosition + new Vector2(world.X, world.Y) - parent * (v.AnchorMax - v.AnchorMin) * delta;
        return v with { Pivot = pivot, AnchoredPosition = anchored };
    }

    /// <summary>
    /// Pivot を四角の上で moved だけ動かしたときに、四角を保つために位置へ足す量。親の座標で返す。
    /// </summary>
    public static Vector3 PivotMove(Vector2 moved, Quaternion rotation, Vector3 scale)
    {
        return Vector3.Transform(new Vector3(moved.X, moved.Y, 0) * scale, rotation);
    }

    /// <summary>
    /// アンカーを替えて、位置と大きさも親に合わせる。伸ばさない軸は、大きさを保って端か中央に寄せる。
    /// 伸ばす軸は、親と同じ大きさにする。
    /// </summary>
    public static RectTransformValues AlignToParent(in RectTransformValues v, Vector2 min, Vector2 max, Vector2 parent)
    {
        var size = Size(v, parent);
        var stretchX = min.X != max.X;
        var stretchY = min.Y != max.Y;
        return v with
        {
            AnchorMin = min,
            AnchorMax = max,
            AnchoredPosition = new Vector2(
                stretchX ? 0 : size.X * (v.Pivot.X - min.X), stretchY ? 0 : size.Y * (v.Pivot.Y - min.Y)),
            SizeDelta = new Vector2(stretchX ? 0 : size.X, stretchY ? 0 : size.Y),
        };
    }

    /// <summary>アンカーの四角の端から、四角の端までの距離。</summary>
    public static RectOffsets Offsets(in RectTransformValues v)
    {
        return new RectOffsets(
            Left: v.AnchoredPosition.X - v.SizeDelta.X * v.Pivot.X,
            Right: -(v.AnchoredPosition.X + v.SizeDelta.X * (1 - v.Pivot.X)),
            Top: -(v.AnchoredPosition.Y + v.SizeDelta.Y * (1 - v.Pivot.Y)),
            Bottom: v.AnchoredPosition.Y - v.SizeDelta.Y * v.Pivot.Y);
    }

    /// <summary><see cref="Offsets"/> の逆。</summary>
    public static RectTransformValues WithOffsets(in RectTransformValues v, RectOffsets offsets)
    {
        var sizeDelta = new Vector2(-offsets.Right - offsets.Left, -offsets.Top - offsets.Bottom);
        var anchored = new Vector2(offsets.Left + sizeDelta.X * v.Pivot.X, offsets.Bottom + sizeDelta.Y * v.Pivot.Y);
        return v with { AnchoredPosition = anchored, SizeDelta = sizeDelta };
    }

    /// <summary>
    /// Scale With Screen Size の倍率。幅の比と高さの比を、対数の上で match（0 が幅、1 が高さ）で混ぜる。
    /// ランタイムの配置と同じ決まりにする。大きさが 0 以下か有限でなければ 1。
    /// </summary>
    public static float CanvasScale(Vector2 screen, Vector2 reference, float match)
    {
        if (!IsPositive(screen.X) || !IsPositive(screen.Y) || !IsPositive(reference.X) || !IsPositive(reference.Y))
        {
            return 1f;
        }
        var blend = float.IsNaN(match) ? 0f : Math.Clamp(match, 0f, 1f);
        var width = MathF.Log2(screen.X / reference.X);
        var height = MathF.Log2(screen.Y / reference.Y);
        return MathF.Pow(2f, float.Lerp(width, height, blend));
    }

    // Pivot の位置。親の左下から測る。
    private static Vector2 PivotPosition(in RectTransformValues v, Vector2 parent)
    {
        return parent * (v.AnchorMin + (v.AnchorMax - v.AnchorMin) * v.Pivot) + v.AnchoredPosition;
    }

    private static bool IsPositive(float value)
    {
        return float.IsFinite(value) && value > 0;
    }
}

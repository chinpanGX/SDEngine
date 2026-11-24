namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>カーブの空間（time と value。value は上が大きい）と、描く領域の画素（y は下が大きい）の変換。</summary>
public sealed record CurveViewTransform(double Width, double Height, (double Min, double Max) TimeRange, (double Min, double Max) ValueRange)
{
    /// <summary>キーと接線の取っ手の当たり判定の半径（画素）。</summary>
    public const double HitRadius = 6;

    public double ToPixelX(double time) => (time - TimeRange.Min) / (TimeRange.Max - TimeRange.Min) * Width;

    public double ToPixelY(double value) => (1 - ((value - ValueRange.Min) / (ValueRange.Max - ValueRange.Min))) * Height;

    public double ToTime(double pixelX) => TimeRange.Min + (pixelX / Width * (TimeRange.Max - TimeRange.Min));

    public double ToValue(double pixelY) => ValueRange.Min + ((1 - (pixelY / Height)) * (ValueRange.Max - ValueRange.Min));

    /// <summary>接線の取っ手の、キーからの長さ（画素）。</summary>
    public const double HandleLength = 30;

    /// <summary>傾き（value / time）の向きの取っ手の、キーからの画素のずれ（出の側。入りの側は符号を逆にする）。傾きが無限のときは真上。</summary>
    public (double Dx, double Dy) HandleOffset(double slope)
    {
        if (double.IsInfinity(slope))
        {
            return (0, -HandleLength);
        }
        var dx = Width / (TimeRange.Max - TimeRange.Min);
        var dy = -slope * Height / (ValueRange.Max - ValueRange.Min);
        var length = Math.Sqrt((dx * dx) + (dy * dy));
        return (dx / length * HandleLength, dy / length * HandleLength);
    }

    /// <summary>キーの画素 (keyX, keyY) から取っ手の画素 (x, y) への傾き（value / time）。真横に近いときは、無限にならないよう横のずれを 1e-3 画素以上にする。</summary>
    public double SlopeTo(double keyX, double keyY, double pixelX, double pixelY)
    {
        var dx = pixelX - keyX;
        if (Math.Abs(dx) < 1e-3)
        {
            dx = 1e-3;
        }
        var time = dx / Width * (TimeRange.Max - TimeRange.Min);
        var value = -(pixelY - keyY) / Height * (ValueRange.Max - ValueRange.Min);
        return value / time;
    }

    /// <summary>画素 (x, y) が、画素 (targetX, targetY) の取っ手に当たるか。</summary>
    public bool HitsPoint(double pixelX, double pixelY, double targetX, double targetY)
    {
        var dx = pixelX - targetX;
        var dy = pixelY - targetY;
        return (dx * dx) + (dy * dy) <= HitRadius * HitRadius;
    }

    /// <summary>画素 (x, y) が、カーブの空間の点 (time, value) の取っ手に当たるか。</summary>
    public bool Hits(double pixelX, double pixelY, double time, double value)
    {
        var dx = pixelX - ToPixelX(time);
        var dy = pixelY - ToPixelY(value);
        return (dx * dx) + (dy * dy) <= HitRadius * HitRadius;
    }
}

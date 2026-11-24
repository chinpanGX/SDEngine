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

    /// <summary>画素 (x, y) が、カーブの空間の点 (time, value) の取っ手に当たるか。</summary>
    public bool Hits(double pixelX, double pixelY, double time, double value)
    {
        var dx = pixelX - ToPixelX(time);
        var dy = pixelY - ToPixelY(value);
        return (dx * dx) + (dy * dy) <= HitRadius * HitRadius;
    }
}

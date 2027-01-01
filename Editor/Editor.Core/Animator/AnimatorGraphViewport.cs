using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Animator;

/// <summary>
/// Animator の図の移動と拡大。画面の点は、図の点 × <see cref="Zoom"/> + (<see cref="OffsetX"/>, <see cref="OffsetY"/>)。
/// 保存しない。Undo にも積まない。
/// </summary>
public sealed class AnimatorGraphViewport : ObservableObject
{
    public const double MinZoom = 0.25;
    public const double MaxZoom = 2;

    // 初めの表示で、図の端に空ける幅（画面のピクセル）。
    private const double Margin = 16;

    private double _offsetX;
    private double _offsetY;
    private double _zoom = 1;
    private double _width;
    private double _height;
    private AnimatorControllerData? _waiting;

    public double OffsetX
    {
        get => _offsetX;
        private set => SetProperty(ref _offsetX, value);
    }

    public double OffsetY
    {
        get => _offsetY;
        private set => SetProperty(ref _offsetY, value);
    }

    public double Zoom
    {
        get => _zoom;
        private set => SetProperty(ref _zoom, value);
    }

    /// <summary>図を出している部品の大きさ（画面のピクセル）。</summary>
    public double Width => _width;

    public double Height => _height;

    /// <summary>大きさが変わっても、移動と倍率は変えない。待たせていた <see cref="FrameAll"/> だけを、ここで行う。</summary>
    public void SetSize(double width, double height)
    {
        _width = width;
        _height = height;
        if (_waiting is { } data && width > 0 && height > 0)
        {
            _waiting = null;
            Frame(data);
        }
    }

    /// <param name="dx">画面のピクセル。</param>
    /// <param name="dy">画面のピクセル。</param>
    public void Pan(double dx, double dy)
    {
        OffsetX += dx;
        OffsetY += dy;
    }

    /// <summary>画面の点 (<paramref name="x"/>, <paramref name="y"/>) の下にある図の点を動かさずに、倍率を掛ける。</summary>
    public void ZoomAt(double x, double y, double factor)
    {
        var graphX = (x - OffsetX) / Zoom;
        var graphY = (y - OffsetY) / Zoom;
        Zoom = Math.Clamp(Zoom * factor, MinZoom, MaxZoom);
        OffsetX = x - (graphX * Zoom);
        OffsetY = y - (graphY * Zoom);
    }

    /// <summary>画面の点を、図の点に直す。</summary>
    public GraphPosition ToGraph(double x, double y)
    {
        return new GraphPosition((float)((x - OffsetX) / Zoom), (float)((y - OffsetY) / Zoom));
    }

    /// <summary>
    /// 全部の箱が、余白を除いた範囲に入る一番大きい倍率にし、中心を合わせる。1 倍より大きくしない。
    /// 大きさがまだ 0 なら、次の <see cref="SetSize"/> で合わせる。
    /// </summary>
    public void FrameAll(AnimatorControllerData data)
    {
        if (_width <= 0 || _height <= 0)
        {
            _waiting = data;
            return;
        }
        _waiting = null;
        Frame(data);
    }

    private void Frame(AnimatorControllerData data)
    {
        double left = double.MaxValue, top = double.MaxValue, right = double.MinValue, bottom = double.MinValue;
        foreach (var state in data.States)
        {
            Include(state.Position, AnimatorGraphGeometry.StateWidth, AnimatorGraphGeometry.StateHeight);
        }
        Include(data.EntryPosition, AnimatorGraphGeometry.FixedNodeWidth, AnimatorGraphGeometry.FixedNodeHeight);
        Include(data.AnyStatePosition, AnimatorGraphGeometry.FixedNodeWidth, AnimatorGraphGeometry.FixedNodeHeight);
        Include(data.ExitPosition, AnimatorGraphGeometry.FixedNodeWidth, AnimatorGraphGeometry.FixedNodeHeight);

        var availableWidth = _width - (Margin * 2);
        var availableHeight = _height - (Margin * 2);
        // 余白だけで埋まる大きさでは、入る倍率が無いので、下限にする。
        var fit = availableWidth > 0 && availableHeight > 0
            ? Math.Min(availableWidth / (right - left), availableHeight / (bottom - top))
            : MinZoom;
        Zoom = Math.Clamp(fit, MinZoom, 1);
        OffsetX = (_width / 2) - ((left + right) / 2 * Zoom);
        OffsetY = (_height / 2) - ((top + bottom) / 2 * Zoom);

        void Include(GraphPosition position, double width, double height)
        {
            left = Math.Min(left, position.X);
            top = Math.Min(top, position.Y);
            right = Math.Max(right, position.X + width);
            bottom = Math.Max(bottom, position.Y + height);
        }
    }
}

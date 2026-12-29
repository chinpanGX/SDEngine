using System.Windows;
using System.Windows.Media;
using SDEngine.Editor.Core.Inspector;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// アンカーのプリセットの図。親の枠、部品の四角、アンカーの線を、<see cref="AnchorPreset.Min"/> と <see cref="AnchorPreset.Max"/> から描く。
/// 伸びる軸には、両端向きの矢印を描く。<see cref="Preset"/> が null なら、親の枠だけを描く。
/// </summary>
public sealed class AnchorPresetIcon : FrameworkElement
{
    public static readonly DependencyProperty PresetProperty = DependencyProperty.Register(
        nameof(Preset), typeof(AnchorPreset), typeof(AnchorPresetIcon), new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty CurrentProperty = DependencyProperty.Register(
        nameof(Current), typeof(AnchorPreset), typeof(AnchorPresetIcon), new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public AnchorPresetIcon()
    {
        // 有効と無効で濃さを変えるので、切り替わったら描き直す。
        IsEnabledChanged += (_, _) => InvalidateVisual();
    }

    public AnchorPreset? Preset
    {
        get => (AnchorPreset?)GetValue(PresetProperty);
        set => SetValue(PresetProperty, value);
    }

    /// <summary>今の設定。<see cref="Preset"/> と同じなら、図の外側に枠を描く。</summary>
    public AnchorPreset? Current
    {
        get => (AnchorPreset?)GetValue(CurrentProperty);
        set => SetValue(CurrentProperty, value);
    }

    protected override void OnRender(DrawingContext context)
    {
        base.OnRender(context);
        var size = Math.Min(ActualWidth, ActualHeight);
        if (size <= 0)
        {
            return;
        }
        var preset = Preset;
        if (preset is not null && Equals(preset, Current))
        {
            context.DrawRectangle(null, Pen("SelectionBackgroundBrush", 2), new Rect(1, 1, ActualWidth - 2, ActualHeight - 2));
        }
        context.PushOpacity(IsEnabled ? 1 : 0.4);

        // 端のアンカーの線が切れないように、親の枠を内側に置く。
        var inset = Math.Round(size * 0.13);
        var side = size - (inset * 2);
        var left = Math.Round((ActualWidth - side) / 2);
        var top = Math.Round((ActualHeight - side) / 2);
        context.DrawRectangle(null, Pen("SubTextColorBrush", 1), new Rect(left + 0.5, top + 0.5, side - 1, side - 1));
        if (preset is null)
        {
            context.Pop();
            return;
        }

        // アンカーの y は上が 1。画面の y は下が大きいので、裏返す。
        var x = Span(preset.Min.X, preset.Max.X, left, side);
        var y = Span(1 - preset.Max.Y, 1 - preset.Min.Y, top, side);
        var rect = new Rect(Math.Round(x.Start) + 0.5, Math.Round(y.Start) + 0.5, Math.Round(x.Length), Math.Round(y.Length));
        context.DrawRectangle(TryFindResource("HoverBackgroundBrush") as Brush, Pen("SubTextColorBrush", 1), rect);

        // アンカーの線は、部品の四角の中では描かない。中央のアンカーの線が、同じ所を通る矢印と重ならない。
        var outside = new CombinedGeometry(
            GeometryCombineMode.Exclude, new RectangleGeometry(new Rect(0, 0, ActualWidth, ActualHeight)), new RectangleGeometry(rect));
        outside.Freeze();
        context.PushClip(outside);
        var anchor = Pen("TextColorBrush", 2);
        foreach (var value in new[] { preset.Min.X, preset.Max.X }.Distinct())
        {
            var lineX = Math.Round(left + (value * side));
            context.DrawLine(anchor, new Point(lineX, top - 1), new Point(lineX, top + side + 1));
        }
        foreach (var value in new[] { preset.Min.Y, preset.Max.Y }.Distinct())
        {
            var lineY = Math.Round(top + ((1 - value) * side));
            context.DrawLine(anchor, new Point(left - 1, lineY), new Point(left + side + 1, lineY));
        }
        context.Pop();

        // 矢印は、アンカーの線より細くする。色が同じなので、太さで見分ける。
        var arrow = Pen("TextColorBrush", 1);
        var center = new Point(rect.X + (rect.Width / 2), rect.Y + (rect.Height / 2));
        if (x.Stretch)
        {
            DrawArrow(context, arrow, new Point(rect.Left + 2, center.Y), new Point(rect.Right - 2, center.Y));
        }
        if (y.Stretch)
        {
            DrawArrow(context, arrow, new Point(center.X, rect.Top + 2), new Point(center.X, rect.Bottom - 2));
        }
        context.Pop();
    }

    // 1 つの軸で、部品の四角が占める範囲。伸びる軸は親の枠のほぼ全体、伸びない軸はアンカーの側に寄せた短い範囲。
    private static (double Start, double Length, bool Stretch) Span(float min, float max, double origin, double side)
    {
        const double Margin = 0.14;
        const double Fixed = 0.42;
        return min != max
            ? (origin + (side * Margin), side * (1 - (Margin * 2)), true)
            : (origin + (side * (Margin + (min * (1 - (Margin * 2) - Fixed)))), side * Fixed, false);
    }

    private static void DrawArrow(DrawingContext context, Pen pen, Point from, Point to)
    {
        context.DrawLine(pen, from, to);
        var direction = to - from;
        direction.Normalize();
        // 小さい図でも、両端の矢じりがつながらない長さにする。
        var head = direction * Math.Min(3, (to - from).Length / 4);
        var wing = new Vector(-head.Y, head.X);
        foreach (var (tip, back) in new[] { (from, head), (to, -head) })
        {
            context.DrawLine(pen, tip, tip + back + wing);
            context.DrawLine(pen, tip, tip + back - wing);
        }
    }

    private Pen Pen(string brushKey, double thickness)
    {
        var pen = new Pen(TryFindResource(brushKey) as Brush, thickness);
        pen.Freeze();
        return pen;
    }
}

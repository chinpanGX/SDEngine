using System.Windows;
using System.Windows.Media;

namespace SDEngine.Editor.Debugger;

/// <summary>折れ線グラフ（<c>lineGraph</c> ウィジェットの画面。FR-DBG-01）。点を左から右へ、最小と最大に合わせて 1 本の線で描く。</summary>
public sealed class LineGraphView : FrameworkElement
{
    public static readonly DependencyProperty PointsProperty = DependencyProperty.Register(
        nameof(Points), typeof(IReadOnlyList<float>), typeof(LineGraphView),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty LengthProperty = DependencyProperty.Register(
        nameof(Length), typeof(int), typeof(LineGraphView),
        new FrameworkPropertyMetadata(0, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty BackgroundProperty = DependencyProperty.Register(
        nameof(Background), typeof(Brush), typeof(LineGraphView),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty StrokeProperty = DependencyProperty.Register(
        nameof(Stroke), typeof(Brush), typeof(LineGraphView),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public IReadOnlyList<float>? Points
    {
        get => (IReadOnlyList<float>?)GetValue(PointsProperty);
        set => SetValue(PointsProperty, value);
    }

    /// <summary>点の数の上限。横の間隔を決める（点が足りなくても、右端に向かって並べる）。</summary>
    public int Length
    {
        get => (int)GetValue(LengthProperty);
        set => SetValue(LengthProperty, value);
    }

    public Brush? Background
    {
        get => (Brush?)GetValue(BackgroundProperty);
        set => SetValue(BackgroundProperty, value);
    }

    public Brush? Stroke
    {
        get => (Brush?)GetValue(StrokeProperty);
        set => SetValue(StrokeProperty, value);
    }

    protected override void OnRender(DrawingContext drawingContext)
    {
        drawingContext.DrawRectangle(Background, null, new Rect(0, 0, ActualWidth, ActualHeight));
        var points = Points;
        if (Stroke is null || points is null || points.Count < 2 || ActualWidth <= 0 || ActualHeight <= 0)
        {
            return;
        }
        var minimum = points.Min();
        var maximum = points.Max();
        var range = maximum - minimum;
        var slots = Math.Max(Length, points.Count) - 1;
        var geometry = new StreamGeometry();
        using (var context = geometry.Open())
        {
            for (var i = 0; i < points.Count; i++)
            {
                var x = ActualWidth * i / slots;
                var y = range > 0 ? ActualHeight - ((points[i] - minimum) / range * (ActualHeight - 4)) - 2 : ActualHeight / 2;
                if (i == 0)
                {
                    context.BeginFigure(new Point(x, y), false, false);
                }
                else
                {
                    context.LineTo(new Point(x, y), true, false);
                }
            }
        }
        geometry.Freeze();
        drawingContext.DrawGeometry(null, new Pen(Stroke, 1), geometry);
    }
}

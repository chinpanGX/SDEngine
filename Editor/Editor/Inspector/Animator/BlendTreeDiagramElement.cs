using System.Windows;
using System.Windows.Media;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Inspector.Animator;

/// <summary>Blend Tree の図。1D は子ごとの重みの三角、2D は子の点。同じ値が子の表にあるので、UI Automation には出さない。</summary>
public sealed class BlendTreeDiagramElement : FrameworkElement
{
    public static readonly DependencyProperty TrianglesProperty = Register<IReadOnlyList<IReadOnlyList<GraphPosition>>>(nameof(Triangles), []);
    public static readonly DependencyProperty PointsProperty = Register<IReadOnlyList<GraphPosition>>(nameof(Points), []);
    public static readonly DependencyProperty SelectedIndexProperty = Register(nameof(SelectedIndex), -1);

    private const double PointSize = 3;
    private const double SelectedPointSize = 5;

    public BlendTreeDiagramElement()
    {
        IsHitTestVisible = false;
        ClipToBounds = true;
    }

    public IReadOnlyList<IReadOnlyList<GraphPosition>> Triangles
    {
        get => (IReadOnlyList<IReadOnlyList<GraphPosition>>)GetValue(TrianglesProperty);
        set => SetValue(TrianglesProperty, value);
    }

    public IReadOnlyList<GraphPosition> Points
    {
        get => (IReadOnlyList<GraphPosition>)GetValue(PointsProperty);
        set => SetValue(PointsProperty, value);
    }

    /// <summary>太く描く子の番号。無ければ -1。</summary>
    public int SelectedIndex
    {
        get => (int)GetValue(SelectedIndexProperty);
        set => SetValue(SelectedIndexProperty, value);
    }

    protected override void OnRender(DrawingContext drawingContext)
    {
        var border = new Pen(Brush("BorderColorBrush"), 1);
        var normal = Brush("SubTextColorBrush");
        var selected = Brush("TextColorBrush");
        drawingContext.DrawRectangle(Brush("InputBackgroundBrush"), border, new Rect(RenderSize));
        if (Points.Count > 0)
        {
            drawingContext.DrawLine(border, new Point(0, ActualHeight / 2), new Point(ActualWidth, ActualHeight / 2));
            drawingContext.DrawLine(border, new Point(ActualWidth / 2, 0), new Point(ActualWidth / 2, ActualHeight));
        }
        for (var i = 0; i < Triangles.Count; i++)
        {
            var pen = new Pen(i == SelectedIndex ? selected : normal, i == SelectedIndex ? 2.5 : 1);
            var line = Triangles[i];
            for (var at = 1; at < line.Count; at++)
            {
                drawingContext.DrawLine(pen, ToPoint(line[at - 1], ActualWidth), ToPoint(line[at], ActualWidth));
            }
        }
        // 点は、縦と横の比を保つために、正方形の中に描く。
        var side = Math.Min(ActualWidth, ActualHeight);
        for (var i = 0; i < Points.Count; i++)
        {
            var size = i == SelectedIndex ? SelectedPointSize : PointSize;
            var point = ToPoint(Points[i], side) + new Vector((ActualWidth - side) / 2, 0);
            drawingContext.DrawEllipse(i == SelectedIndex ? selected : normal, null, point, size, size);
        }
    }

    private static DependencyProperty Register<T>(string name, T defaultValue)
    {
        return DependencyProperty.Register(name, typeof(T), typeof(BlendTreeDiagramElement),
            new FrameworkPropertyMetadata(defaultValue, FrameworkPropertyMetadataOptions.AffectsRender));
    }

    private Point ToPoint(GraphPosition position, double width) => new(position.X * width, position.Y * ActualHeight);

    // 色が見つからなければ、描かない。
    private Brush? Brush(string key) => TryFindResource(key) as Brush;
}

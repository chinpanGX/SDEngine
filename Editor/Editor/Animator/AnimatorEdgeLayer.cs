using System.Windows;
using System.Windows.Media;
using SDEngine.Editor.Core.Animator;

namespace SDEngine.Editor.Animator;

/// <summary>Animator の図の矢印を描く層。箱の下に置く。当たりは取らない（選ぶのは、図の座標で計算する）。</summary>
public sealed class AnimatorEdgeLayer : FrameworkElement
{
    private const double Thickness = 1.5;
    private const double SelectedThickness = 3;
    private const double ArrowLength = 12;
    private const double ArrowWidth = 10;

    private IReadOnlyList<AnimatorEdge> _edges = [];
    private AnimatorEdge? _selected;

    public AnimatorEdgeLayer()
    {
        IsHitTestVisible = false;
    }

    public void Show(IReadOnlyList<AnimatorEdge> edges, AnimatorEdge? selected)
    {
        _edges = edges;
        _selected = selected;
        InvalidateVisual();
    }

    protected override void OnRender(DrawingContext drawingContext)
    {
        var normal = Brush("SubTextColorBrush");
        var selected = Brush("TextColorBrush");
        var defaultState = Brush("AnimatorDefaultStateBrush");
        foreach (var edge in _edges)
        {
            // 行き先の状態が無い遷移は、点を持たない。
            if (edge.Points.Count == 0)
            {
                continue;
            }
            // 番号が 0 の線は、Entry から既定の状態への線。遷移ではないので、選んだ形にはならない。
            var isSelected = edge.FileId != 0 && _selected is { } picked && picked.FileId == edge.FileId && picked.Owner == edge.Owner;
            var brush = edge.FileId == 0 ? defaultState : isSelected ? selected : normal;
            var pen = new Pen(brush, isSelected ? SelectedThickness : Thickness);
            for (var index = 1; index < edge.Points.Count; ++index)
            {
                drawingContext.DrawLine(pen, ToPoint(edge.Points[index - 1]), ToPoint(edge.Points[index]));
            }
            drawingContext.DrawGeometry(brush, null, ArrowHead(edge));
        }
    }

    private static Geometry ArrowHead(AnimatorEdge edge)
    {
        var (point, direction) = AnimatorGraphGeometry.Arrow(edge);
        var center = ToPoint(point);
        var along = new Vector(direction.X, direction.Y) * (ArrowLength / 2);
        var across = new Vector(-direction.Y, direction.X) * (ArrowWidth / 2);
        var geometry = new StreamGeometry();
        using (var context = geometry.Open())
        {
            context.BeginFigure(center + along, isFilled: true, isClosed: true);
            context.LineTo(center - along + across, isStroked: false, isSmoothJoin: false);
            context.LineTo(center - along - across, isStroked: false, isSmoothJoin: false);
        }
        geometry.Freeze();
        return geometry;
    }

    private static Point ToPoint(SDEngine.Editor.Core.Assets.GraphPosition position) => new(position.X, position.Y);

    // 色が見つからなければ、描かない。
    private Brush? Brush(string key) => TryFindResource(key) as Brush;
}

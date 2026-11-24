using System.ComponentModel;
using System.Windows;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Core.Inspector.Volume;

namespace SDEngine.Editor.Inspector.Volume;

/// <summary>
/// Curve の編集部品（FR-INS-10）。0〜1 の正方形にカーブとキーを描き、マウスの入力を <see cref="CurveEditorViewModel"/> に渡すだけ
/// （判断は ViewModel。左クリック: キーをつかむ、空きなら追加。右クリック: キーを削除）。
/// </summary>
public sealed class CurveEditorControl : FrameworkElement
{
    private const int Segments = 64;
    private CurveEditorViewModel? _model;

    public CurveEditorControl()
    {
        Height = 120;
        MinWidth = 120;
        Focusable = false;
        System.Windows.Automation.AutomationProperties.SetAutomationId(this, "Inspector.CurveEditor");
        DataContextChanged += (_, e) =>
        {
            if (_model is not null)
            {
                _model.PropertyChanged -= OnModelChanged;
            }
            _model = e.NewValue as CurveEditorViewModel;
            if (_model is not null)
            {
                _model.PropertyChanged += OnModelChanged;
            }
            InvalidateVisual();
        };
    }

    private CurveViewTransform View => new(ActualWidth, ActualHeight, (0, 1), (0, 1));

    private void OnModelChanged(object? sender, PropertyChangedEventArgs e) => InvalidateVisual();

    protected override void OnRender(DrawingContext context)
    {
        var area = new Rect(0, 0, ActualWidth, ActualHeight);
        var back = TryFindResource("ComponentHeaderBackgroundBrush") as Brush ?? Brushes.DimGray;
        var line = TryFindResource("BorderColorBrush") as Brush ?? Brushes.Gray;
        var text = TryFindResource("SubTextColorBrush") as Brush ?? Brushes.LightGray;
        context.DrawRectangle(back, new Pen(line, 1), area);
        if (_model is null || ActualWidth <= 0 || ActualHeight <= 0)
        {
            return;
        }
        var view = View;
        var curve = _model.Curve;
        var pen = new Pen(text, 1.5);
        var figure = new StreamGeometry();
        using (var geometry = figure.Open())
        {
            for (var i = 0; i <= Segments; i++)
            {
                var time = (double)i / Segments;
                var point = new Point(view.ToPixelX(time), Math.Clamp(view.ToPixelY(curve.Evaluate(time)), 0, ActualHeight));
                if (i == 0)
                {
                    geometry.BeginFigure(point, false, false);
                }
                else
                {
                    geometry.LineTo(point, true, false);
                }
            }
        }
        figure.Freeze();
        context.DrawGeometry(null, pen, figure);
        foreach (var key in curve.Keys)
        {
            context.DrawEllipse(text, null, new Point(view.ToPixelX(key.Time), view.ToPixelY(key.Value)), 3.5, 3.5);
        }
    }

    protected override void OnMouseLeftButtonDown(MouseButtonEventArgs e)
    {
        if (_model is null)
        {
            return;
        }
        var point = e.GetPosition(this);
        var view = View;
        var index = _model.HitTest(view, point.X, point.Y);
        if (index < 0)
        {
            index = _model.AddKey(view.ToTime(point.X), view.ToValue(point.Y));
        }
        if (index >= 0)
        {
            _model.BeginDrag(index);
            CaptureMouse();
        }
        e.Handled = true;
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        if (_model is not null && IsMouseCaptured)
        {
            var point = e.GetPosition(this);
            _model.DragTo(View.ToTime(point.X), View.ToValue(point.Y));
        }
    }

    protected override void OnMouseLeftButtonUp(MouseButtonEventArgs e)
    {
        if (_model is not null && IsMouseCaptured)
        {
            _model.EndDrag();
            ReleaseMouseCapture();
        }
    }

    protected override void OnMouseRightButtonDown(MouseButtonEventArgs e)
    {
        if (_model is null)
        {
            return;
        }
        var point = e.GetPosition(this);
        var index = _model.HitTest(View, point.X, point.Y);
        if (index >= 0)
        {
            _model.RemoveKey(index);
        }
        e.Handled = true;
    }
}

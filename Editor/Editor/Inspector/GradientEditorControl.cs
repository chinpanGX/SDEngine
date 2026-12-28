using System.ComponentModel;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Core.Inspector;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// 色の変化の帯と点。マウスの入力を <see cref="GradientEditorViewModel"/> に渡すだけ
/// （判断は ViewModel。左クリック: 点を選んでドラッグ、帯の空きに点を追加してそのままドラッグ。Delete: 選んだ点を削除）。
/// 点を <see cref="Button"/> にするのは、UI Automation からも選べるようにするため。
/// </summary>
public sealed class GradientEditorControl : Canvas
{
    private GradientEditorViewModel? _model;

    public GradientEditorControl()
    {
        Height = GradientEditorViewModel.Height;
        MinWidth = 120;
        Focusable = true;
        DataContextChanged += (_, e) => Attach(e.NewValue as GradientEditorViewModel);
        SizeChanged += (_, _) => PlaceKeys();
    }

    protected override void OnRender(DrawingContext context)
    {
        base.OnRender(context);
        var width = ActualWidth - GradientEditorViewModel.KeySize;
        if (_model is null || width <= 0)
        {
            return;
        }
        var colors = _model.BandColors;
        var stops = colors.Select((color, index) =>
            new GradientStop((Color)ColorConverter.ConvertFromString(color), (double)index / (colors.Count - 1)));
        var band = new LinearGradientBrush(new GradientStopCollection(stops), 0);
        band.Freeze();
        var area = new Rect(GradientEditorViewModel.KeySize / 2, GradientEditorViewModel.KeySize, width, GradientEditorViewModel.BandHeight);
        context.DrawRectangle(TryFindResource("ComponentHeaderBackgroundBrush") as Brush, null, area);
        context.DrawRectangle(band, null, area);
    }

    // 塗っていない所でも、マウスの入力を受ける。
    protected override HitTestResult HitTestCore(PointHitTestParameters hitTestParameters)
    {
        return new PointHitTestResult(this, hitTestParameters.HitPoint);
    }

    // 点の Button より先に受ける。Button に渡すと、マウスを捕まえられて、点を動かせない。
    protected override void OnPreviewMouseLeftButtonDown(MouseButtonEventArgs e)
    {
        if (_model is null)
        {
            return;
        }
        // 先にフォーカスを移して、数の欄に入れている途中の値を、選びなおす前の点に確定させる。
        Focus();
        var point = e.GetPosition(this);
        _model.Press(point.X, point.Y, ActualWidth);
        CaptureMouse();
        e.Handled = true;
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        if (_model is not null && IsMouseCaptured)
        {
            _model.DragTo(GradientEditorViewModel.TimeAt(e.GetPosition(this).X, ActualWidth));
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

    // Alt+Tab などでキャプチャを失ったときは、ドラッグを取りやめる（EndDrag のあとなら何もしない）。
    protected override void OnLostMouseCapture(MouseEventArgs e)
    {
        _model?.CancelDrag();
    }

    protected override void OnKeyDown(KeyEventArgs e)
    {
        if (e.Key == Key.Delete && _model?.Selected is not null)
        {
            _model.RemoveSelected();
            e.Handled = true;
        }
    }

    private void Attach(GradientEditorViewModel? model)
    {
        if (_model is not null)
        {
            _model.PropertyChanged -= OnModelChanged;
        }
        _model = model;
        if (_model is not null)
        {
            _model.PropertyChanged += OnModelChanged;
        }
        Refresh();
    }

    private void OnModelChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(GradientEditorViewModel.BandColors))
        {
            Refresh();
        }
    }

    private void Refresh()
    {
        GradientKeyViewModel[] keys = _model is null ? [] : [.. _model.AlphaKeys, .. _model.ColorKeys];
        if (!keys.SequenceEqual(Children.OfType<Button>().Select(button => button.DataContext)))
        {
            Children.Clear();
            foreach (var key in keys)
            {
                Children.Add(CreateButton(key));
            }
        }
        PlaceKeys();
        InvalidateVisual();
    }

    private Button CreateButton(GradientKeyViewModel key)
    {
        var button = new Button
        {
            DataContext = key,
            Width = GradientEditorViewModel.KeySize,
            Height = GradientEditorViewModel.KeySize,
        };
        button.SetResourceReference(StyleProperty, "GradientKeyButton");
        button.SetBinding(AutomationProperties.AutomationIdProperty, new Binding(nameof(GradientKeyViewModel.AutomationId)));
        button.Click += (_, _) =>
        {
            Focus();
            key.Select();
        };
        SetTop(button, key.IsAlpha ? 0 : GradientEditorViewModel.Height - GradientEditorViewModel.KeySize);
        return button;
    }

    private void PlaceKeys()
    {
        foreach (var button in Children.OfType<Button>())
        {
            var time = ((GradientKeyViewModel)button.DataContext).Time;
            SetLeft(button, GradientEditorViewModel.PositionOf(time, ActualWidth) - (GradientEditorViewModel.KeySize / 2));
        }
    }
}

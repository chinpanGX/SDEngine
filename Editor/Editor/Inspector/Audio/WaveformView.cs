using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Media;

namespace SDEngine.Editor.Inspector.Audio;

/// <summary>
/// 音の波形を、中央から上下に対称の棒で描く。点（0〜1）の数に関わらず、幅いっぱいに伸び縮みする。
/// 点が無いときは、背景だけを描く。
/// </summary>
public sealed class WaveformView : FrameworkElement
{
    // 上下に残す余白の合計（px）。
    private const double VerticalPadding = 4.0;

    public static readonly DependencyProperty PeaksProperty = DependencyProperty.Register(
        nameof(Peaks), typeof(IReadOnlyList<float>), typeof(WaveformView),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty BackgroundProperty = DependencyProperty.Register(
        nameof(Background), typeof(Brush), typeof(WaveformView),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty StrokeProperty = DependencyProperty.Register(
        nameof(Stroke), typeof(Brush), typeof(WaveformView),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public IReadOnlyList<float>? Peaks
    {
        get => (IReadOnlyList<float>?)GetValue(PeaksProperty);
        set => SetValue(PeaksProperty, value);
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

    // 返さないと、AutomationId が UI 自動化から見えない。
    protected override AutomationPeer OnCreateAutomationPeer()
    {
        return new FrameworkElementAutomationPeer(this);
    }

    protected override void OnRender(DrawingContext drawingContext)
    {
        drawingContext.DrawRectangle(Background, null, new Rect(0, 0, ActualWidth, ActualHeight));
        var peaks = Peaks;
        if (peaks is null || peaks.Count == 0 || Stroke is null)
        {
            return;
        }
        var barCount = (int)Math.Ceiling(ActualWidth);
        var center = ActualHeight / 2.0;
        var scale = (ActualHeight - VerticalPadding) / 2.0;
        for (var x = 0; x < barCount; x++)
        {
            var begin = (int)((long)x * peaks.Count / barCount);
            var end = Math.Max(begin + 1, (int)((long)(x + 1) * peaks.Count / barCount));
            var value = 0.0f;
            for (var index = begin; index < end && index < peaks.Count; index++)
            {
                value = Math.Max(value, peaks[index]);
            }
            // 無音でも、中央に高さ 2 の線を残す。
            var half = Math.Max(1.0, value * scale);
            drawingContext.DrawRectangle(Stroke, null, new Rect(x, center - half, 1, half * 2.0));
        }
    }
}

using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Audio;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Inspector.Audio;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>音の波形の部品が描く画素と、音の Inspector とのつなぎ。</summary>
public sealed class WaveformViewTests
{
    private const int Height = 64;

    // 前の半分が 1、後ろの半分が 0.5。
    private static readonly float[] StepPeaks = [.. Enumerable.Repeat(1.0f, 128), .. Enumerable.Repeat(0.5f, 128)];

    /// <summary>黒い背景に白い棒で描き、画素が白かどうかを [x, y] で返す。</summary>
    private static bool[,] Draw(IReadOnlyList<float>? peaks, int width)
    {
        var view = new WaveformView { Width = width, Height = Height, Background = Brushes.Black, Stroke = Brushes.White, Peaks = peaks };
        view.Measure(new Size(width, Height));
        view.Arrange(new Rect(0, 0, width, Height));
        var bitmap = new RenderTargetBitmap(width, Height, 96, 96, PixelFormats.Pbgra32);
        bitmap.Render(view);
        var pixels = new byte[width * Height * 4];
        bitmap.CopyPixels(pixels, width * 4, 0);
        var white = new bool[width, Height];
        for (var y = 0; y < Height; y++)
        {
            for (var x = 0; x < width; x++)
            {
                var red = pixels[(((y * width) + x) * 4) + 2];
                Assert.True(red is < 50 or > 200, $"({x}, {y}) が黒でも白でもない: {red}");
                white[x, y] = red > 200;
            }
        }
        return white;
    }

    private static void AssertColumn(bool[,] white, int x, int firstWhite, int lastWhite)
    {
        for (var y = 0; y < Height; y++)
        {
            Assert.True(white[x, y] == (y >= firstWhite && y <= lastWhite), $"({x}, {y})");
        }
    }

    [Fact]
    public void DrawsMirroredBars() => StaTest.Run(() =>
    {
        var white = Draw(StepPeaks, 256);
        AssertColumn(white, 64, 2, 61);
        AssertColumn(white, 192, 17, 46);
    });

    [Theory]
    [InlineData(512)]
    [InlineData(100)]
    public void FollowsTheWidth(int width) => StaTest.Run(() =>
    {
        var white = Draw(StepPeaks, width);
        Assert.True(white[width / 4, 2]);
        Assert.False(white[width * 3 / 4, 2]);
        Assert.True(white[width * 3 / 4, 17]);
    });

    [Fact]
    public void DrawsOnlyTheBackground_WithoutPeaks() => StaTest.Run(() =>
    {
        foreach (var peaks in new IReadOnlyList<float>?[] { null, Array.Empty<float>() })
        {
            var white = Draw(peaks, 256);
            Assert.DoesNotContain(true, white.Cast<bool>());
        }
        var silent = Draw(new float[256], 256);
        for (var x = 0; x < 256; x++)
        {
            AssertColumn(silent, x, 31, 32);
        }
    });

    [Fact]
    public void TheInspectorBindsThePeaks() => StaTest.Run(() =>
    {
        const string ClipPath = "Assets/Audio/sine.wav";
        ThemeInputPartsTests.EnsureThemedApplication();
        var schema = SchemaDocument.Load(System.IO.Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        var selection = new AssetSelectionService();
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), new UndoStack(), schema, assetSelection: selection,
            audioClipOpener: path => new AudioClipInspectorViewModel(path, "000000000000000000000000000000c4", channel, queries));
        selection.Select(ClipPath);
        var viewModel = Assert.IsType<AudioClipInspectorViewModel>(inspector.AssetInfo);
        var query = Assert.Single(channel.SentEnvelopes, envelope => envelope.Type == QueryAudioClip.MessageType);
        var result = new QueryAudioClipResult
        {
            Found = true,
            LengthSeconds = 1.0f,
            Frequency = 48000,
            ChannelCount = 1,
            Peaks = [.. Enumerable.Repeat(0.5f, 256)],
        };
        channel.RaiseMessage(
            Envelope.Create(EnvelopeKind.Response, QueryAudioClipResult.MessageType, result) with { Corr = query.Corr, Ok = true });
        // 答えを待つ側の続きは、あとから動く。
        Assert.True(SpinWait.SpinUntil(
            () =>
            {
                Dispatcher.CurrentDispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
                return viewModel.TogglePreviewCommand.CanExecute(null);
            },
            TimeSpan.FromSeconds(10)));
        var panel = new InspectorPanel { DataContext = new InspectorPanelViewModel(inspector) };

        ThemeInputPartsTests.Host(panel, _ =>
        {
            string TextOf(string id) =>
                Descendants<TextBlock>(panel).Single(text => AutomationProperties.GetAutomationId(text) == id).Text;

            var waveform = Assert.Single(Descendants<WaveformView>(panel));
            Assert.Equal("Inspector.AudioClip.Waveform", AutomationProperties.GetAutomationId(waveform));
            Assert.Equal(64, waveform.ActualHeight);
            Assert.True(waveform.ActualWidth > 0);
            Assert.Equal(256, waveform.Peaks!.Count);
            Assert.NotNull(waveform.Stroke);
            Assert.NotNull(waveform.Background);
            Assert.Equal("0:01.000", TextOf("Inspector.AudioClip.Length"));
            Assert.Equal("48000 Hz", TextOf("Inspector.AudioClip.Frequency"));
            Assert.Equal("Mono", TextOf("Inspector.AudioClip.Channels"));
            var button = Descendants<Button>(panel).Single(
                candidate => AutomationProperties.GetAutomationId(candidate) == "Inspector.AudioClip.Preview");
            Assert.Equal("Play", button.Content);
            Assert.True(button.IsEnabled);
        });
    });

    private static IEnumerable<T> Descendants<T>(DependencyObject root) where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(root); index++)
        {
            var child = VisualTreeHelper.GetChild(root, index);
            if (child is T match)
            {
                yield return match;
            }
            foreach (var inner in Descendants<T>(child))
            {
                yield return inner;
            }
        }
    }
}

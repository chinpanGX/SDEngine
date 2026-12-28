using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using SDEngine.Editor.Core.GameView;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.GameView;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.GameView;

/// <summary>Game View のツールバーの Mute Audio のボタンが、ViewModel の MuteAudio につながっている。</summary>
public sealed class MuteAudioButtonTests
{
    [Fact]
    public void TheButtonTogglesMuteAudio() => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new GameViewViewModel(channel);
        var panel = new GameViewPanel { DataContext = viewModel };
        var window = new Window
        {
            Content = panel,
            Width = 600,
            Height = 400,
            WindowStartupLocation = WindowStartupLocation.Manual,
            Left = -32000,
            Top = -32000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        window.Show();
        try
        {
            window.UpdateLayout();
            channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));
            channel.Clear();

            var button = Assert.Single(
                Descendants<ToggleButton>(panel),
                candidate => AutomationProperties.GetAutomationId(candidate) == "GameView.Toolbar.MuteAudio");
            Assert.Equal("Mute Audio", button.Content);
            Assert.False(button.IsChecked);
            var toggle = (IToggleProvider)new ToggleButtonAutomationPeer(button).GetPattern(PatternInterface.Toggle);

            toggle.Toggle();
            Assert.True(viewModel.MuteAudio);
            Assert.True(Assert.Single(channel.Sent<SetAudioMute>()).Muted);

            toggle.Toggle();
            Assert.False(viewModel.MuteAudio);
            Assert.Equal(2, channel.Sent<SetAudioMute>().Count);
            Assert.False(channel.Sent<SetAudioMute>()[1].Muted);
            Assert.False(viewModel.ShowStats);
        }
        finally
        {
            window.Close();
        }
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

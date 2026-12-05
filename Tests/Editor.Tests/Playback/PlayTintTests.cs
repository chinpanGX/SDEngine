using SDEngine.Editor.Core.Playback;
using Xunit;

namespace SDEngine.Editor.Tests.Playback;

// 再生の状態ごとの、エディタに重ねる色と、再生と一時停止のボタンの塗り
public sealed class PlayTintTests
{
    [Theory]
    [InlineData("stopped", false, false, false)]
    [InlineData("playing", true, true, false)]
    [InlineData("paused", true, false, true)]
    public void StateDecidesTintAndButtonHighlight(string state, bool tint, bool play, bool pause)
    {
        var viewModel = new PlaybackViewModel(_ => { });
        // 既定の stopped からは変わらないので、先に別の状態を通す。
        viewModel.OnPlayStateChanged(state == "playing" ? "paused" : "playing");
        viewModel.OnPlayStateChanged(state);
        Assert.Equal(tint, viewModel.IsPlayTintVisible);
        Assert.Equal(play, viewModel.IsPlayHighlighted);
        Assert.Equal(pause, viewModel.IsPauseHighlighted);
    }

    [Fact]
    public void ChangingTheStateNotifiesTheThreeProperties()
    {
        var viewModel = new PlaybackViewModel(_ => { });
        var changed = new List<string?>();
        viewModel.PropertyChanged += (_, e) => changed.Add(e.PropertyName);
        viewModel.OnPlayStateChanged("playing");
        Assert.Contains(nameof(PlaybackViewModel.IsPlayTintVisible), changed);
        Assert.Contains(nameof(PlaybackViewModel.IsPlayHighlighted), changed);
        Assert.Contains(nameof(PlaybackViewModel.IsPauseHighlighted), changed);
    }
}

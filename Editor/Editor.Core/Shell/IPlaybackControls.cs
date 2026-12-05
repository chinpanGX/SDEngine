using System.ComponentModel;
using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Shell;

/// <summary>
/// 再生、一時停止、コマ送りのコマンドと Time Scale の値（0〜4、既定 1）。
/// 再生制御の <c>PlaybackViewModel</c> がこの口を実装し、<c>MainWindowViewModel</c> で差し替える。
/// </summary>
public interface IPlaybackControls : INotifyPropertyChanged
{
    ICommand PlayCommand { get; }

    ICommand PauseCommand { get; }

    ICommand StepCommand { get; }

    double TimeScale { get; set; }

    /// <summary>再生中と一時停止中に真。エディタに再生中の色を重ねる。</summary>
    bool IsPlayTintVisible { get; }

    /// <summary>再生中に真。再生ボタンを塗る。</summary>
    bool IsPlayHighlighted { get; }

    /// <summary>一時停止中に真。一時停止ボタンを塗る。</summary>
    bool IsPauseHighlighted { get; }
}

/// <summary>まだ作っていない間の、使えない（<c>CanExecute</c> が偽の）コマンドと、値 1 の Time Scale。</summary>
public sealed class UnavailablePlaybackControls : IPlaybackControls
{
    public ICommand PlayCommand { get; } = new RelayCommand(() => { }, () => false);

    public ICommand PauseCommand { get; } = new RelayCommand(() => { }, () => false);

    public ICommand StepCommand { get; } = new RelayCommand(() => { }, () => false);

    public double TimeScale
    {
        get => 1.0;
        set { }
    }

    public bool IsPlayTintVisible => false;

    public bool IsPlayHighlighted => false;

    public bool IsPauseHighlighted => false;

    public event PropertyChangedEventHandler? PropertyChanged
    {
        add { }
        remove { }
    }
}

using System.ComponentModel;
using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Shell;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>再生の口の偽物。呼ばれたコマンドの名前を <see cref="Calls"/> に順に足す。</summary>
public sealed class FakePlaybackControls : IPlaybackControls
{
    public FakePlaybackControls()
    {
        PlayCommand = new RelayCommand(() => Calls.Add("Play"));
        PauseCommand = new RelayCommand(() => Calls.Add("Pause"));
        StepCommand = new RelayCommand(() => Calls.Add("Step"));
    }

    public List<string> Calls { get; } = [];

    public ICommand PlayCommand { get; }

    public ICommand PauseCommand { get; }

    public ICommand StepCommand { get; }

    public double TimeScale { get; set; } = 1.0;

    public bool IsPlayTintVisible => false;

    public bool IsPlayHighlighted => false;

    public bool IsPauseHighlighted => false;

    public event PropertyChangedEventHandler? PropertyChanged
    {
        add { }
        remove { }
    }
}

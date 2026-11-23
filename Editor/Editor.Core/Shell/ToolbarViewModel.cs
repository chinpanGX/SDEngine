using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Shell;

/// <summary>ツールの 4 つ、Pivot / Center、Global / Local の切替と、再生の口（<see cref="IPlaybackControls"/>）。</summary>
public sealed class ToolbarViewModel
{
    public ToolbarViewModel(ToolState tools, IPlaybackControls playback)
    {
        Tools = tools;
        Playback = playback;
        SelectToolCommand = new RelayCommand<TransformTool>(tools.SelectTool);
        SelectPivotCommand = new RelayCommand<PivotMode>(tools.SelectPivot);
        SelectSpaceCommand = new RelayCommand<ToolSpace>(tools.SelectSpace);
    }

    public ToolState Tools { get; }

    public IPlaybackControls Playback { get; }

    public ICommand SelectToolCommand { get; }

    public ICommand SelectPivotCommand { get; }

    public ICommand SelectSpaceCommand { get; }
}

using System.Windows;
using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Shell;

namespace SDEngine.Editor;

/// <summary>
/// メニューの行き先のうち、画面だけで済むもの（Exit、About）。ほかは、作る要件で差し替えるまで使えない。
/// </summary>
public sealed class WindowShellCommands : UnavailableShellCommands
{
    public WindowShellCommands(Window owner)
    {
        Exit = new RelayCommand(owner.Close);
        About = new RelayCommand(() => MessageBox.Show(owner, "SDEngine Editor", "About", MessageBoxButton.OK));
    }

    public override ICommand Exit { get; }

    public override ICommand About { get; }
}

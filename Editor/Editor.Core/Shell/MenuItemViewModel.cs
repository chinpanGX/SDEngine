using System.Windows.Input;

namespace SDEngine.Editor.Core.Shell;

/// <summary>メニューの 1 項目。子が無い項目（葉）はコマンドを持ち、子がある項目は見出しだけを持つ。</summary>
public sealed class MenuItemViewModel
{
    public MenuItemViewModel(
        string header, ICommand? command = null, string inputGestureText = "", IReadOnlyList<MenuItemViewModel>? children = null)
    {
        Header = header;
        Command = command;
        InputGestureText = inputGestureText;
        Children = children ?? [];
    }

    public string Header { get; }

    public ICommand? Command { get; }

    /// <summary>ショートカットの表示（<c>Ctrl+S</c> など）。実際のキーの割り当ては <c>ShortcutMap</c>。</summary>
    public string InputGestureText { get; }

    public IReadOnlyList<MenuItemViewModel> Children { get; }
}

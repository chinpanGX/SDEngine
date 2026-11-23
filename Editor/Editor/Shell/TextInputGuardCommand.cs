using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;

namespace SDEngine.Editor.Shell;

/// <summary>
/// 入力欄（TextBox、PasswordBox、編集できる ComboBox）にフォーカスがあるあいだは実行しない <see cref="ICommand"/>（FR-EDT-07）。
/// Q や Delete のような修飾キーの無いショートカットが、文字の入力や削除を奪わないようにする。実行できるかは、中身のコマンドに従う。
/// </summary>
public sealed class TextInputGuardCommand : ICommand
{
    private readonly ICommand _inner;

    public TextInputGuardCommand(ICommand inner)
    {
        ArgumentNullException.ThrowIfNull(inner);
        _inner = inner;
    }

    public event EventHandler? CanExecuteChanged
    {
        add => _inner.CanExecuteChanged += value;
        remove => _inner.CanExecuteChanged -= value;
    }

    public bool CanExecute(object? parameter)
    {
        return !IsTextInputFocused(Keyboard.FocusedElement) && _inner.CanExecute(parameter);
    }

    public void Execute(object? parameter)
    {
        if (CanExecute(parameter))
        {
            _inner.Execute(parameter);
        }
    }

    /// <summary>文字を打てる部品にフォーカスがあるか。</summary>
    public static bool IsTextInputFocused(IInputElement? focused)
    {
        return focused is TextBoxBase or PasswordBox or ComboBox { IsEditable: true };
    }
}

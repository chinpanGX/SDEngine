using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Shell;

/// <summary>
/// フォーカスのある <see cref="TextBox"/> の入力中の文字を、結び付け（Binding）の <c>UpdateSource()</c> で確定する（FR-EDT-08）。
/// WPF の <c>TextBox</c> の自分の取り消しは切ってある（<c>IsUndoEnabled="False"</c>）ので、Undo の前にこれで確定し、
/// 確定が 1 つのコマンドとして積まれてから、エディタの Undo を呼ぶ。
/// </summary>
public sealed class FocusedTextCommitter : IPendingInputCommitter
{
    public void Commit()
    {
        if (Keyboard.FocusedElement is not TextBox textBox)
        {
            return;
        }
        BindingOperations.GetBindingExpression(textBox, TextBox.TextProperty)?.UpdateSource();
    }
}

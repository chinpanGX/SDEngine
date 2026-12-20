using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;

namespace SDEngine.Editor.Shell;

/// <summary>
/// 修飾キーの無いキー 1 つに当たる <see cref="InputGesture"/>。入力欄（TextBox、PasswordBox、編集できる ComboBox）から来たキーには当たらない。
/// Q や Delete のようなショートカットが、文字の入力や削除を奪わないようにする。
/// </summary>
public sealed class PlainKeyGesture(Key key) : InputGesture
{
    // 当たったと答えると、WPF はコマンドを実行しないときもキーを処理済みにし、入力欄に文字が届かない。
    // そのため、コマンドの CanExecute ではなく、ここで外す。
    public override bool Matches(object targetElement, InputEventArgs inputEventArgs)
    {
        if (inputEventArgs is not KeyEventArgs e)
        {
            return false;
        }
        // IME がオンのときは、Key が ImeProcessed になり、押したキーは ImeProcessedKey に入る。
        var pressed = e.Key == Key.ImeProcessed ? e.ImeProcessedKey : e.Key;
        return pressed == key && Keyboard.Modifiers == ModifierKeys.None && !IsTextInput(e.OriginalSource);
    }

    private static bool IsTextInput(object source) => source is TextBoxBase or PasswordBox or ComboBox { IsEditable: true };
}

using System.Windows;
using SDEngine.Editor.Core.Playback;

namespace SDEngine.Editor.Shell;

/// <summary>PlayerPrefs を消す前の確認。OK か Cancel を聞く。初めに選ばれているのは Cancel。</summary>
internal sealed class MessageBoxClearPlayerPrefsPrompt(Window owner) : IClearPlayerPrefsPrompt
{
    public bool Confirm()
    {
        return MessageBox.Show(
            owner, "PlayerPrefs の値を、すべて消します。元に戻せません。", "Clear All PlayerPrefs",
            MessageBoxButton.OKCancel, MessageBoxImage.Warning, MessageBoxResult.Cancel) == MessageBoxResult.OK;
    }
}

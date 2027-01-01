using System.Windows;
using SDEngine.Editor.Core.AudioMixer;

namespace SDEngine.Editor.AudioMixer;

/// <summary>使っているグループを消す前の確認。参照の数を出し、OK か Cancel を聞く。</summary>
internal sealed class MessageBoxAudioMixerDeletePrompt(Window owner) : IAudioMixerDeletePrompt
{
    public bool Confirm(string groupName, int openCount, int closedCount)
    {
        var text = $"グループ「{groupName}」と、その下のグループは、Audio Source の Output で使われています。\n\n"
            + $"開いているシーンと Prefab: {openCount} 件\nほかのファイル: {closedCount} 件\n\n"
            + "消すと、開いているシーンと Prefab の Output は空になります。ほかのファイルは書き換えません。";
        return MessageBox.Show(owner, text, "Delete Group", MessageBoxButton.OKCancel, MessageBoxImage.Warning, MessageBoxResult.Cancel) == MessageBoxResult.OK;
    }
}

using System.Windows;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Project;

/// <summary>
/// 未保存の編集がある Profile が外部で書き換えられたときの確認（FR-PRJ-03）。「ファイルの内容を読み込む」と「自分の編集を残す」の
/// 2 つで聞く（MessageBox の「はい」「いいえ」に割り当てる）。
/// </summary>
internal sealed class MessageBoxReloadPrompt : IReloadConflictPrompt
{
    private readonly Window _owner;

    public MessageBoxReloadPrompt(Window owner)
    {
        _owner = owner;
    }

    public ReloadChoice Ask(string name, string path)
    {
        var text = $"{path} が外部で書き換えられましたが、{name} には未保存の編集があります。\n\n"
            + "はい: ファイルの内容を読み込む（自分の編集は Undo で戻せます）\n"
            + "いいえ: 自分の編集を残す";
        var result = MessageBox.Show(_owner, text, "ファイルが書き換えられました", MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No);
        return result == MessageBoxResult.Yes ? ReloadChoice.LoadFromFile : ReloadChoice.KeepMine;
    }
}

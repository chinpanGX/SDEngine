using System.Windows;
using SDEngine.Editor.Core.Project;

namespace SDEngine.Editor.Project;

/// <summary>アセットを削除する前の確認。名前を並べ、OK か Cancel を聞く。</summary>
internal sealed class MessageBoxAssetDeletePrompt(Window owner) : IAssetDeletePrompt
{
    private const int MaxListed = 10;

    public bool Confirm(IReadOnlyList<string> paths)
    {
        var text = "次のアセットを、ごみ箱に入れます。エディタの Undo では戻せません。\n\n" + string.Join("\n", paths.Take(MaxListed));
        if (paths.Count > MaxListed)
        {
            text += $"\nほか {paths.Count - MaxListed} 件";
        }
        return MessageBox.Show(owner, text, "Delete", MessageBoxButton.OKCancel, MessageBoxImage.Warning, MessageBoxResult.Cancel) == MessageBoxResult.OK;
    }
}

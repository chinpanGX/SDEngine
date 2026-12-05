using System.Windows;
using SDEngine.Editor.Core.Prefab;

namespace SDEngine.Editor.Project;

/// <summary>
/// すでに Prefab のインスタンスのエンティティから Prefab を作るときの確認。「Original Prefab」と「Prefab Variant」の
/// 2 つで聞く（MessageBox の「はい」「いいえ」に割り当てる。「キャンセル」は作らない）。
/// </summary>
internal sealed class MessageBoxPrefabCreateChoice(Window owner) : IPrefabCreateChoice
{
    public PrefabCreateKind Ask(string entityName)
    {
        var text = $"{entityName} は、すでに Prefab のインスタンスです。どちらを作りますか。\n\n"
            + "はい: Original Prefab（新しい Prefab を作り、つなぎ直す）\n"
            + "いいえ: Prefab Variant（元の Prefab を引き継ぐ）";
        return MessageBox.Show(owner, text, "Create Prefab", MessageBoxButton.YesNoCancel, MessageBoxImage.Question, MessageBoxResult.Cancel) switch
        {
            MessageBoxResult.Yes => PrefabCreateKind.Original,
            MessageBoxResult.No => PrefabCreateKind.Variant,
            _ => PrefabCreateKind.Cancel,
        };
    }
}

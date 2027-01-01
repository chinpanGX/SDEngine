using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Project;

/// <summary>アセットの名前の変更と移動を、開いている文書と選択につなぐ。</summary>
public static class AssetMove
{
    /// <summary>
    /// 動かした Animator Controller の文書のパスを移し、選択も新しいパスにする。ほかの種類の文書と選択は変えない。
    /// 選択が古いパスのままだと、次に同じ名前で作ったアセットを選んでも、選択の変更として届かない。
    /// </summary>
    public static void Connect(AssetDatabase database, OpenAssetDocuments documents, AssetSelectionService selection)
    {
        database.Moved += (from, to) =>
        {
            documents.MoveAnimatorControllers(database.FullPath(from), database.FullPath(to));
            if (selection.Path is { } path && AssetTypeResolver.Resolve(path) == AssetTypeResolver.AnimatorController
                && AssetDatabase.IsSameOrUnder(path, from))
            {
                selection.Select(to + path[from.Length..]);
            }
        };
    }
}

using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Project;

/// <summary>アセットの削除を、Project と、消えたアセットを見ている画面につなぐ。</summary>
public static class AssetDeletion
{
    /// <summary>Project に削除を入れ、消えたアセットの文書を閉じて、参照していた欄と行を作り直すようにする。</summary>
    public static void Connect(
        ProjectViewModel project, AssetDeleter deleter, AssetDatabase database, OpenAssetDocuments documents,
        InspectorViewModel inspector, HierarchyViewModel hierarchy)
    {
        project.Deleter = deleter;
        deleter.Deleted += paths =>
        {
            foreach (var path in paths)
            {
                documents.Close(database.FullPath(path));
            }
            inspector.Refresh();
            hierarchy.RefreshPrefabStates();
        };
    }
}

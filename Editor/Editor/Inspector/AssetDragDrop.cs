using System.Windows;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Project;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// 参照の欄へのドロップで、ドラッグの中身（WPF の <see cref="IDataObject"/>）を読む（FR-INS-07）。アセットは <see cref="AssetDragData"/>
/// （Project の一覧から。FR-PRJ-02）、エンティティは Hierarchy の行（<see cref="EntityFormat"/>。GUID を「,」でつないだ文字）。
/// 受けるかどうかの判断は ViewModel が行う（ここは読むだけ）。
/// </summary>
internal static class AssetDragDrop
{
    /// <summary>Hierarchy のドラッグが載せる、エンティティの GUID の並び（「,」区切り）の形式名。</summary>
    public const string EntityFormat = "SDEngine.EntityIds";

    public static AssetDragData? ReadAsset(IDataObject data)
    {
        return data.GetDataPresent(AssetDragData.DataFormat) && data.GetData(AssetDragData.DataFormat) is string text
            && AssetDragData.TryParse(text, out var asset)
            ? asset
            : null;
    }

    public static IReadOnlyList<EntityId> ReadEntities(IDataObject data)
    {
        if (!data.GetDataPresent(EntityFormat) || data.GetData(EntityFormat) is not string text)
        {
            return [];
        }
        var ids = new List<EntityId>();
        foreach (var part in text.Split(',', StringSplitOptions.RemoveEmptyEntries))
        {
            if (!EntityId.TryParse(part, out var id))
            {
                return [];
            }
            ids.Add(id);
        }
        return ids;
    }

    public static string WriteEntities(IEnumerable<EntityId> ids)
    {
        return string.Join(',', ids);
    }
}

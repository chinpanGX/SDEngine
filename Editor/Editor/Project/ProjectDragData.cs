using System.IO;
using System.Text;
using System.Windows;
using SDEngine.Editor.Core.Project;

namespace SDEngine.Editor.Project;

/// <summary>
/// Project の一覧からのドラッグが運ぶ <see cref="DataObject"/> を作る（FR-PRJ-02）。載せる形式は 3 つ:
/// Project の中の移動（<see cref="MoveFormat"/>。フォルダへ落とす。FR-PRJ-05）、アセットの中身（<see cref="AssetDragData.DataFormat"/>。
/// Hierarchy と Inspector のアセット欄が読む）、GUID だけ（<see cref="AssetDragData.GuidFormat"/>。ランタイムの Scene View の子ウィンドウが
/// OLE で読む。UTF-16 の文字列を、そのままのバイト列で載せる）。
/// </summary>
public static class ProjectDragData
{
    /// <summary>Project の中の移動（行の配列）の形式名。</summary>
    public const string MoveFormat = "SDEngine.Editor.ProjectItems";

    /// <param name="items">ドラッグする行（選んだ行）。</param>
    /// <param name="asset">運ぶアセット。無い（フォルダ、GUID の表に無い）ときは、Project の中の移動だけ。</param>
    public static DataObject Create(AssetItemViewModel[] items, AssetDragData? asset)
    {
        var data = new DataObject(MoveFormat, items);
        if (asset is not null)
        {
            data.SetData(AssetDragData.DataFormat, asset.Serialize());
            data.SetData(AssetDragData.GuidFormat, new MemoryStream(Encoding.Unicode.GetBytes(asset.Guid.ToString())));
        }
        return data;
    }
}

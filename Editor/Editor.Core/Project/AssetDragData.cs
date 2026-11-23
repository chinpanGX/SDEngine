using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Project;

/// <summary>
/// ドラッグで運ぶアセットの中身（FR-INS-07）。アセットの GUID、サブアセットの <c>fileID</c>、種類を持つ。
/// ドラッグ元（Project の一覧。FR-PRJ-02）が作り、ドロップ先（アセット参照の欄）が <see cref="Accepts"/> で種類を調べて受ける。
/// 参照の値は <c>{"guid", "fileID"}</c>（D-CNV-09）。サブアセットでない普通のアセットの <c>fileID</c> は <see cref="MainAssetFileId"/>。
/// </summary>
/// <param name="Guid">アセット（サブアセットは親のアセット）の GUID。</param>
/// <param name="FileId">サブアセットの <c>fileID</c>。普通のアセットは <see cref="MainAssetFileId"/>。</param>
/// <param name="AssetType">種類の名前（<see cref="AssetTypeResolver"/>。<c>t:</c> の名前と同じ）。</param>
public sealed record AssetDragData(AssetGuid Guid, long FileId, string AssetType)
{
    /// <summary>WPF の <c>DataObject</c> に載せるときの形式名。値は <see cref="Serialize"/> の文字列。</summary>
    public const string DataFormat = "SDEngine.AssetDragData";

    /// <summary>
    /// ランタイムの Scene View の子ウィンドウ（OLE の <c>IDropTarget</c>）が読む、GUID だけの形式名（<c>ViewDropTarget</c>。FR-PLC-02）。
    /// 値は GUID の文字列（UTF-16）。
    /// </summary>
    public const string GuidFormat = "SDEngine.AssetGuid";

    /// <summary>サブアセットでない普通のアセットを指すときの <c>fileID</c>。</summary>
    public const long MainAssetFileId = 0;

    public bool IsSubAsset => FileId != MainAssetFileId;

    /// <summary>
    /// 欄が求める種類（<c>assetType</c>）に、この種類を割り当てられるか。同じ種類のほか、型情報の <c>Texture</c> は Texture2D を受ける
    /// （<c>t:Texture</c> と同じ別名）。
    /// </summary>
    public static bool IsCompatible(string requiredType, string actualType)
    {
        return string.Equals(requiredType, actualType, StringComparison.Ordinal)
            || (requiredType == "Texture" && actualType == AssetTypeResolver.Texture2D);
    }

    public bool Accepts(string requiredType)
    {
        return IsCompatible(requiredType, AssetType);
    }

    /// <summary>コンポーネントの値に書く参照（<c>{"guid", "fileID"}</c>）。</summary>
    public JsonObject ToReference()
    {
        return new JsonObject { ["guid"] = Guid.ToString(), ["fileID"] = FileId };
    }

    /// <summary>Project の一覧の 1 行から作る。GUID が無い（表に無い）行と、種類の無い行は null。</summary>
    public static AssetDragData? FromItem(AssetItemViewModel item, AssetDatabase database)
    {
        ArgumentNullException.ThrowIfNull(item);
        ArgumentNullException.ThrowIfNull(database);
        if (item.IsFolder || item.AssetType is null || !database.TryGetGuid(item.RelativePath, out var guid))
        {
            return null;
        }
        return new AssetDragData(guid, item.SubAssetFileId?.FileId ?? MainAssetFileId, item.AssetType);
    }

    /// <summary><c>DataObject</c> に載せる文字列。</summary>
    public string Serialize()
    {
        return new JsonObject { ["guid"] = Guid.ToString(), ["fileID"] = FileId, ["type"] = AssetType }.ToJsonString();
    }

    public static bool TryParse(string? text, out AssetDragData data)
    {
        data = null!;
        if (string.IsNullOrWhiteSpace(text))
        {
            return false;
        }
        try
        {
            if (JsonNode.Parse(text) is not JsonObject json
                || json["guid"] is not JsonValue guidNode || !guidNode.TryGetValue<string>(out var guidText)
                || !AssetGuid.TryParse(guidText, out var guid)
                || json["fileID"] is not JsonValue idNode || !idNode.TryGetValue<long>(out var fileId)
                || json["type"] is not JsonValue typeNode || !typeNode.TryGetValue<string>(out var type) || type.Length == 0)
            {
                return false;
            }
            data = new AssetDragData(guid, fileId, type);
            return true;
        }
        catch (JsonException)
        {
            return false;
        }
    }
}

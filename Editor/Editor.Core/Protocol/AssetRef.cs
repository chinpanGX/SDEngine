using System.Text.Json.Nodes;

namespace SDEngine.Editor.Core.Protocol;

/// <summary>アセットの参照（GUID と fileID。02_規約 §3.3）。</summary>
public readonly record struct AssetRef(string Guid, long FileId)
{
    /// <summary>通信とシーンの JSON が使う形（<c>{"guid": ..., "fileID": ...}</c>）。</summary>
    public JsonObject ToJson()
    {
        return new JsonObject { ["guid"] = Guid, ["fileID"] = FileId };
    }
}

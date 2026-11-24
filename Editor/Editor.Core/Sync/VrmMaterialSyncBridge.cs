using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// VRM のマテリアルの上書きを Runtime に送る（FR-TOON-07）。値が 1 つ変わるたびに DocPatch を 1 つ送る。
/// guid は <c>.vrm</c> の GUID、path は <c>vrmMaterialOverrides/&lt;materialIndex&gt;/&lt;key&gt;</c>。数値は数、色は <c>{r,g,b,a}</c>（D-ENG-61 (1)）。
/// </summary>
public sealed class VrmMaterialSyncBridge : IDisposable
{
    private readonly VrmMaterialOverrides _document;
    private readonly IRuntimeChannel _channel;

    public VrmMaterialSyncBridge(VrmMaterialOverrides document, IRuntimeChannel channel)
    {
        _document = document;
        _channel = channel;
        document.ValueChanged += OnValueChanged;
    }

    public void Dispose()
    {
        _document.ValueChanged -= OnValueChanged;
    }

    private void OnValueChanged(object? sender, VrmMaterialValueChangedEventArgs e)
    {
        if (_document.Guid is not { } guid)
        {
            return;
        }
        if (e.IsTexture && e.TextureGuid is null)
        {
            return; // shortcut: Runtime は元のテクスチャへ戻せない。外した結果は、保存して再読み込みで反映する。
        }
        JsonNode value = e.IsTexture
            ? new JsonObject { ["fileID"] = 0, ["guid"] = e.TextureGuid, ["type"] = 3 }
            : e.Value.Length == 4
            ? new JsonObject { ["r"] = e.Value[0], ["g"] = e.Value[1], ["b"] = e.Value[2], ["a"] = e.Value[3] }
            : JsonValue.Create(e.Value[0]);
        var path = $"vrmMaterialOverrides/{e.MaterialIndex}/{e.Key}";
        _channel.Send(Envelope.Create(EnvelopeKind.Command, DocPatch.MessageType, new DocPatch { Guid = guid, Path = path, Value = value }));
    }
}

using System.Globalization;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// Render Pipeline Asset の編集（変更、Undo、Redo。<see cref="RenderPipelineAssetDocument.Changed"/>）を、ランタイムへ送る。
/// 変わった項目ごとに DocPatch（path は YAML のキー名、value は新しい値の JSON）を送る。参照（Default Volume Profile）が変わったときは、
/// 文書ごとの置き換え（DocSet。body はファイルと同じ YAML）を送る。.meta が無く GUID が決まらないときは送らない（接続時の全体送りも GUID が要る）。
/// </summary>
public sealed class RenderPipelineAssetEditSender : IDisposable
{
    private readonly RenderPipelineAssetDocument _document;
    private readonly IRuntimeChannel _channel;
    private RenderPipelineAssetValues _sent;

    public RenderPipelineAssetEditSender(RenderPipelineAssetDocument document, IRuntimeChannel channel)
    {
        _document = document;
        _channel = channel;
        _sent = document.Values;
        document.Changed += OnChanged;
    }

    public void Dispose()
    {
        _document.Changed -= OnChanged;
    }

    private void OnChanged(object? sender, EventArgs e)
    {
        var before = _sent;
        var after = _document.Values;
        _sent = after;
        if (before.SameAs(after) || RenderPipelineAssetSyncSource.GuidOf(_document) is not { } guid)
        {
            return;
        }
        if (before.DefaultVolumeProfile != after.DefaultVolumeProfile)
        {
            var set = new DocSet { Guid = guid, Kind = RenderPipelineAssetSyncSource.Kind, Body = RenderPipelineAssetSerializer.Write(_document) };
            _channel.Send(Envelope.Create(EnvelopeKind.Command, DocSet.MessageType, set));
        }
        foreach (var (path, value) in Differences(before, after))
        {
            var patch = new DocPatch { Guid = guid, Path = path, Value = value };
            _channel.Send(Envelope.Create(EnvelopeKind.Command, DocPatch.MessageType, patch));
        }
    }

    /// <summary>変わった項目の、YAML のキー名と新しい値（参照は DocSet で送るので含めない）。</summary>
    internal static IEnumerable<(string Path, JsonNode? Value)> Differences(RenderPipelineAssetValues a, RenderPipelineAssetValues b)
    {
        if (a.RenderingPath != b.RenderingPath) yield return ("m_RenderingPath", JsonValue.Create(b.RenderingPath));
        if (a.DepthPriming != b.DepthPriming) yield return ("m_DepthPriming", JsonValue.Create(b.DepthPriming));
        if (a.Hdr != b.Hdr) yield return ("m_Hdr", JsonValue.Create(b.Hdr));
        if (a.HdrOutput != b.HdrOutput) yield return ("m_HdrOutput", JsonValue.Create(b.HdrOutput));
        if (a.RenderScale != b.RenderScale) yield return ("m_RenderScale", JsonValue.Create(b.RenderScale));
        if (a.ShadowMaxDistance != b.ShadowMaxDistance) yield return ("m_ShadowMaxDistance", JsonValue.Create(b.ShadowMaxDistance));
        if (a.ShadowCascadeCount != b.ShadowCascadeCount) yield return ("m_ShadowCascadeCount", JsonValue.Create(b.ShadowCascadeCount));
        if (a.ShadowResolution != b.ShadowResolution) yield return ("m_ShadowResolution", JsonValue.Create(b.ShadowResolution));
        if (a.GradingMode != b.GradingMode) yield return ("m_GradingMode", JsonValue.Create(b.GradingMode));
        if (a.LutSize != b.LutSize) yield return ("m_LutSize", JsonValue.Create(b.LutSize));
        if (a.ToonReceiveSsao != b.ToonReceiveSsao) yield return ("m_ToonReceiveSsao", JsonValue.Create(b.ToonReceiveSsao));
        if (a.ToonReceiveSsr != b.ToonReceiveSsr) yield return ("m_ToonReceiveSsr", JsonValue.Create(b.ToonReceiveSsr));
        if (!a.RendererFeatures.SequenceEqual(b.RendererFeatures))
        {
            var array = new JsonArray();
            foreach (var feature in b.RendererFeatures)
            {
                array.Add(new JsonObject { ["name"] = feature.Name, ["enabled"] = feature.Enabled });
            }
            yield return ("m_RendererFeatures", array);
        }
        if (!a.UpscalerPriority.SequenceEqual(b.UpscalerPriority))
        {
            var array = new JsonArray();
            foreach (var kind in b.UpscalerPriority)
            {
                array.Add(JsonValue.Create(kind));
            }
            yield return ("upscalerPriority", array);
        }
    }
}

using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// 開いた Material の編集を、ランタイムへ送る。
/// 値が 1 つだけ変わったときは <c>DocPatch</c>（path は <c>m_SavedProperties.m_Floats._Metallic</c> の形）、
/// 複数の値が変わったとき（Undo、Redo、まとめた変更）やシェーダが変わったときは、ファイルと同じ YAML を <c>DocSet</c> で送る。
/// 横の <c>.meta</c> が無い Material（GUID が引けないもの）は送らない。
/// つながっていないあいだは <see cref="SyncSession"/> が送らない（つないだときの全体送りには Material が入らないので、保存していない編集は、保存したときに追いつく）。
/// </summary>
public sealed class MaterialSyncBridge : IDisposable
{
    public const string MaterialKind = "Material";

    private const string SavedProperties = "m_SavedProperties";

    private readonly MaterialStore _store;
    private readonly IRuntimeChannel _channel;
    private readonly Dictionary<MaterialDocument, Dictionary<string, string>> _baselines = [];

    public MaterialSyncBridge(MaterialStore store, IRuntimeChannel channel)
    {
        _store = store;
        _channel = channel;
        _store.Opened += OnOpened;
        _store.Closed += OnClosed;
    }

    public void Dispose()
    {
        _store.Opened -= OnOpened;
        _store.Closed -= OnClosed;
        foreach (var document in _baselines.Keys)
        {
            document.Changed -= OnChanged;
        }
        _baselines.Clear();
    }

    private void OnOpened(MaterialDocument document)
    {
        _baselines[document] = Capture(document);
        document.Changed += OnChanged;
    }

    private void OnClosed(MaterialDocument document)
    {
        document.Changed -= OnChanged;
        _baselines.Remove(document);
    }

    private void OnChanged(object? sender, EventArgs e)
    {
        if (sender is not MaterialDocument document || document.Guid is not { } guid || !_baselines.TryGetValue(document, out var before))
        {
            return;
        }
        var after = Capture(document);
        _baselines[document] = after;
        var changed = after.Keys.Where(key => !before.TryGetValue(key, out var old) || old != after[key]).ToList();
        if (changed.Count == 0)
        {
            return;
        }
        if (changed.Count == 1 && ToPatch(document, changed[0]) is { } patch)
        {
            _channel.Send(Envelope.Create(EnvelopeKind.Command, DocPatch.MessageType, new DocPatch { Guid = guid, Path = patch.Path, Value = patch.Value }));
            return;
        }
        _channel.Send(Envelope.Create(EnvelopeKind.Command, DocSet.MessageType,
            new DocSet { Guid = guid, Kind = MaterialKind, Body = MaterialSerializer.Write(document) }));
    }

    /// <summary>送る対象の値を、キーを「種類:名前」、値を文字列にして取る（差を調べる用）。</summary>
    private static Dictionary<string, string> Capture(MaterialDocument document)
    {
        var values = new Dictionary<string, string> { ["shader"] = document.ShaderGuid ?? "" };
        foreach (var name in LitMaterialProperties.FloatDefaults.Keys.Union(ParticlesUnlitProperties.FloatDefaults.Keys)
                     .Union(ParticlesUnlitProperties.SoftParticlesDefaults.Keys))
        {
            values["f:" + name] = document.GetFloat(name).ToString("R", System.Globalization.CultureInfo.InvariantCulture);
        }
        foreach (var name in LitMaterialProperties.ColorDefaults.Keys.Union(ParticlesUnlitProperties.ColorDefaults.Keys))
        {
            values["c:" + name] = document.GetColor(name).ToString();
        }
        foreach (var name in LitMaterialProperties.TextureNames.Union(ParticlesUnlitProperties.TextureNames))
        {
            var texture = document.GetTexture(name);
            values["t:" + name] = $"{texture.Guid}/{texture.FileId}";
        }
        return values;
    }

    private static (string Path, JsonNode Value)? ToPatch(MaterialDocument document, string key)
    {
        if (key.Length < 3 || key[1] != ':')
        {
            return null;
        }
        var name = key[2..];
        switch (key[0])
        {
            case 'f':
                return ($"{SavedProperties}.m_Floats.{name}", JsonValue.Create(document.GetFloat(name))!);
            case 'c':
                var color = document.GetColor(name);
                return ($"{SavedProperties}.m_Colors.{name}", new JsonArray(color.R, color.G, color.B, color.A));
            case 't':
                var texture = document.GetTexture(name);
                return ($"{SavedProperties}.m_TexEnvs.{name}", new JsonObject
                {
                    ["guid"] = texture.Guid ?? new string('0', 32),
                    ["fileID"] = texture.FileId,
                });
            default:
                return null;
        }
    }
}

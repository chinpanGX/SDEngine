using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// シーンの環境（RenderSettings。FR-LGT-01）の編集と Undo を、DocPatch でランタイムへ送る。guid はシーンの .meta の guid、
/// path は <c>RenderSettings.m_Sun</c>、<c>RenderSettings.m_AmbientIntensity</c>、<c>RenderSettings.m_ReflectionIntensity</c>。
/// シーンが未保存で .meta が無いときは送らない（保存後の全体送りでそろう）。ランタイム由来の変更は送り返さない。
/// </summary>
public sealed class EnvironmentEditSender : IDisposable
{
    private readonly SceneDocument _scene;
    private readonly IRuntimeChannel _channel;

    public EnvironmentEditSender(SceneDocument scene, IRuntimeChannel channel)
    {
        _scene = scene;
        _channel = channel;
        scene.Changed += OnChanged;
    }

    public void Dispose()
    {
        _scene.Changed -= OnChanged;
    }

    private void OnChanged(object? sender, SceneChangedEventArgs e)
    {
        if (e.FromRuntime || GuidOf(_scene) is not { } guid)
        {
            return;
        }
        foreach (var change in e.Changes.OfType<EnvironmentChanged>())
        {
            if (change.Before.SunFileId != change.After.SunFileId)
            {
                Send(guid, "RenderSettings.m_Sun", JsonValue.Create(change.After.SunFileId));
            }
            if (change.Before.AmbientIntensity != change.After.AmbientIntensity)
            {
                Send(guid, "RenderSettings.m_AmbientIntensity", JsonValue.Create(change.After.AmbientIntensity));
            }
            if (change.Before.ReflectionIntensity != change.After.ReflectionIntensity)
            {
                Send(guid, "RenderSettings.m_ReflectionIntensity", JsonValue.Create(change.After.ReflectionIntensity));
            }
        }
    }

    private void Send(string guid, string path, JsonNode? value)
    {
        var patch = new DocPatch { Guid = guid, Path = path, Value = value };
        _channel.Send(Envelope.Create(EnvelopeKind.Command, DocPatch.MessageType, patch));
    }

    /// <summary>シーンのファイルの <c>.meta</c> の guid。無い、読めないときは null。</summary>
    public static string? GuidOf(SceneDocument scene)
    {
        if (scene.FilePath is not { } path || !File.Exists(path + ".meta"))
        {
            return null;
        }
        try
        {
            foreach (var line in File.ReadLines(path + ".meta"))
            {
                if (line.StartsWith("guid:", StringComparison.Ordinal))
                {
                    return line["guid:".Length..].Trim();
                }
            }
        }
        catch (IOException)
        {
        }
        return null;
    }
}

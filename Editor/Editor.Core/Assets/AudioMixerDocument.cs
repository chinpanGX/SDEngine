using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// メモリ上の Audio Mixer（<c>.mixer</c>）。値に入れない項目とドキュメント（加工、外した子、音量でない値）は、
/// 読んだ木のまま持ち、書き戻す。
/// </summary>
public sealed class AudioMixerDocument : SettingsAssetDocument<AudioMixerData>
{
    // 新しいファイルも文字列から読んで作るので、読む側だけが作る。
    internal AudioMixerDocument(string? path, AudioMixerData data, List<SceneYaml.Document> source)
        : base(path, data)
    {
        Source = source;
    }

    public AudioMixerData Data => Value;

    /// <summary>読んだドキュメント。ファイルの中の順。</summary>
    internal List<SceneYaml.Document> Source { get; }

    private protected override string Label => "Audio Mixer";

    private protected override string Write()
    {
        return AudioMixerSerializer.Write(this);
    }
}

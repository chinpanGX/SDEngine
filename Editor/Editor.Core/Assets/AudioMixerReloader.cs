using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>開いている Audio Mixer（<c>.mixer</c>）の外部の変更を読み直し、1 つの編集として取り込む。</summary>
public sealed class AudioMixerReloader : SettingsAssetReloader<AudioMixerDocument, AudioMixerData>
{
    private readonly OpenAssetDocuments _documents;

    public AudioMixerReloader(
        OpenAssetDocuments documents, AssetDatabase database, AssetWatcher watcher, IReloadConflictPrompt prompt, UndoStack undo, LogStore? logs = null)
        : base(database, watcher, prompt, undo, logs)
    {
        _documents = documents;
    }

    private protected override string Extension => ".mixer";

    private protected override AudioMixerDocument? Find(string fullPath) => _documents.FindAudioMixer(fullPath);

    private protected override AudioMixerDocument Read(string yaml, string? path) => AudioMixerSerializer.Read(yaml, path);

    private protected override string Write(AudioMixerDocument document) => AudioMixerSerializer.Write(document);

    private protected override IUndoableCommand Replace(AudioMixerDocument open, AudioMixerDocument loaded) =>
        AudioMixerCommands.Replace(open, loaded);

    private protected override bool IsFormatError(Exception exception) => exception is AudioMixerException;
}

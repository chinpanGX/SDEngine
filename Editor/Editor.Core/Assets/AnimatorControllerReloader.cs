using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>開いている Animator Controller（<c>.controller</c>）の外部の変更を読み直し、1 つの編集として取り込む。</summary>
public sealed class AnimatorControllerReloader : SettingsAssetReloader<AnimatorControllerDocument, AnimatorControllerData>
{
    private readonly OpenAssetDocuments _documents;

    public AnimatorControllerReloader(
        OpenAssetDocuments documents, AssetDatabase database, AssetWatcher watcher, IReloadConflictPrompt prompt, UndoStack undo, LogStore? logs = null)
        : base(database, watcher, prompt, undo, logs)
    {
        _documents = documents;
    }

    private protected override string Extension => ".controller";

    private protected override AnimatorControllerDocument? Find(string fullPath) => _documents.FindAnimatorController(fullPath);

    private protected override AnimatorControllerDocument Read(string yaml, string? path) => AnimatorControllerSerializer.Read(yaml, path);

    private protected override string Write(AnimatorControllerDocument document) => AnimatorControllerSerializer.Write(document);

    private protected override IUndoableCommand Replace(AnimatorControllerDocument open, AnimatorControllerDocument loaded) =>
        AnimatorControllerCommands.Replace(open, loaded);

    private protected override bool IsFormatError(Exception exception) => exception is AnimatorControllerException;
}

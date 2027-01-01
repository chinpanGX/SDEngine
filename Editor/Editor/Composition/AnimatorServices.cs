using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Animator;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Composition;

/// <summary>Animator のパネルの組み立て。窓が、閉じるときに破棄する。</summary>
internal sealed class AnimatorServices : IDisposable
{
    private readonly AnimatorLiveState _live;

    public AnimatorServices(
        AssetServices assets, SceneDocument scene, SelectionService selection, UndoStack undo,
        IRuntimeChannel channel, PlaybackViewModel playback, RuntimeEventRouter events, PlayEntityStore playEntity,
        Action<AnimatorGraphInspectorViewModel?> showInspector)
    {
        _live = new AnimatorLiveState(channel, playback);
        // 1 つの種類に受け手は 1 つなので、登録はここの 1 回だけにする。
        _live.Attach(events);
        Window = new AnimatorWindowViewModel(
            assets.Documents, undo, assets.Selection, assets.FullPath, selection, assets.Catalog, showInspector,
            scene, assets.PathOfGuid, _live, playEntity);
    }

    /// <summary>1 つだけ作る。閉じたパネルを開き直しても、同じ Controller を出すため。</summary>
    public AnimatorWindowViewModel Window { get; }

    public void Dispose()
    {
        Window.Dispose();
        _live.Dispose();
    }
}

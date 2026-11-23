using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Scene;

/// <summary>
/// 終了時（と、New Scene、Open Scene の前）の保存確認（FR-EDT-09）。未保存のシーンと、未保存のアセット（Profile、Material）の
/// どちらかがあれば、Save、Don't Save、Cancel の 3 つを聞く。Save は <see cref="SaveService.Save"/>（全部書けなければ、続けない）。
/// </summary>
public sealed class UnsavedChangesGuard
{
    private readonly SceneDocument _scene;
    private readonly DirtyAssetTracker _assets;
    private readonly IUnsavedChangesPrompt _prompt;
    private readonly SaveService _save;

    public UnsavedChangesGuard(SceneDocument scene, DirtyAssetTracker assets, IUnsavedChangesPrompt prompt, SaveService save)
    {
        _scene = scene;
        _assets = assets;
        _prompt = prompt;
        _save = save;
    }

    /// <summary>未保存のシーン、または未保存のアセットがある。</summary>
    public bool HasUnsavedChanges => _scene.IsDirty || _assets.HasDirty;

    /// <summary>
    /// 続けてよいか（終了する、別のシーンに替える）。未保存が無ければ、聞かずに true。
    /// Save を選んで全部書けたときと、Don't Save のときは true。Cancel と、書けなかったときは false。
    /// </summary>
    public bool ConfirmCanDiscard()
    {
        if (!HasUnsavedChanges)
        {
            return true;
        }
        var choice = _prompt.Ask(
            _scene.IsDirty ? _scene.DisplayName : null,
            [.. _assets.DirtyAssets.Select(asset => asset.Name)]);
        return choice switch
        {
            UnsavedChoice.Save => _save.Save(),
            UnsavedChoice.DontSave => true,
            _ => false,
        };
    }
}

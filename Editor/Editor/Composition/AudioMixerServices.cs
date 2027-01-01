using System.Windows;
using SDEngine.Editor.AudioMixer;
using SDEngine.Editor.Core.AudioMixer;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Composition;

/// <summary>Audio Mixer のパネルの組み立て。</summary>
internal static class AudioMixerServices
{
    /// <summary>プロジェクトが無いとき（GUID の表が無い）は、何も出さない形を返す。</summary>
    public static AudioMixerViewModel Create(
        Window window, AssetServices assets, SceneDocument scene, UndoStack undo, PrefabStage? prefabStage, IRuntimeChannel channel, LogStore logs)
    {
        return assets.Database is { } database
            ? new AudioMixerViewModel(
                assets.Selection, database, assets.Documents, undo, channel,
                new AudioMixerGroupUsage(scene, prefabStage, database, logs), new MessageBoxAudioMixerDeletePrompt(window))
            : new AudioMixerViewModel();
    }
}

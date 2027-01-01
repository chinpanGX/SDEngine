using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.AudioMixer;

// 加工の操作。どれも Undo 1 回。できない操作と、何も変わらない操作は、何も変えずに偽を返す。
public sealed partial class AudioMixerViewModel
{
    /// <summary>グループの並びの終わりに、加工を足す。</summary>
    /// <param name="typeName"><see cref="AudioMixerEffectTypes.All"/> の名前。</param>
    public bool AddEffect(long group, string typeName)
    {
        if (Document is not { } document || AudioMixerEffectTypes.Find(typeName) is null)
        {
            return false;
        }
        // 番号と GUID は、ここで 1 回だけ作る。Redo でも同じものになる。
        var created = document.NewEffect(typeName);
        return Apply("Add Audio Mixer Effect", data => AudioMixerEffectEdit.AddEffect(data, group, created));
    }

    public bool RemoveEffect(long effect)
    {
        return Apply("Remove Audio Mixer Effect", data => AudioMixerEffectEdit.RemoveEffect(data, effect));
    }

    /// <param name="index">動かしたあとの、グループの中の添字。</param>
    public bool MoveEffect(long effect, int index)
    {
        return Apply("Move Audio Mixer Effect", data => AudioMixerEffectEdit.MoveEffect(data, effect, index));
    }

    public bool SetEffectBypass(long effect, bool isBypassed)
    {
        return Apply("Set Effect Bypass", data => AudioMixerEffectEdit.SetEffectBypass(data, effect, isBypassed));
    }

    /// <param name="value">ファイルの値。選んでいる Snapshot に入れる。</param>
    public bool SetEffectValue(long effect, string parameter, float value)
    {
        return Apply(
            "Set Effect Value",
            data => AudioMixerEffectEdit.SetEffectValue(data, effect, parameter, AudioMixerEdit.SelectedSnapshot(data), value));
    }

    public bool ExposeEffectParameter(long effect, string parameter)
    {
        return Apply("Expose Effect Parameter", data => AudioMixerEffectEdit.ExposeEffectParameter(data, effect, parameter));
    }

    // 名前を付けた項目の行に出す「グループ / 加工 / 項目」。鍵は、項目の m_GUID。
    private static Dictionary<string, string> EffectTargets(AudioMixerData data)
    {
        var targets = new Dictionary<string, string>();
        foreach (var group in data.Groups)
        {
            foreach (var effect in group.Effects)
            {
                foreach (var (name, guid) in effect.ParameterGuids)
                {
                    targets.TryAdd(guid, $"{group.Name} / {effect.TypeName} / {name}");
                }
            }
        }
        return targets;
    }
}

namespace SDEngine.Editor.Core.Assets;

/// <summary>Audio Mixer の編集が受け付けられない（無いグループ、無い Snapshot、有限でない音量）。</summary>
public sealed class AudioMixerEditException(string message) : Exception(message);

/// <summary>Audio Mixer の値の編集。どれも元の値を変えずに、新しい値を返す。グループと Snapshot は fileID で指す。</summary>
public static class AudioMixerEdit
{
    /// <summary>渡された Snapshot の音量だけを変える。値は -80〜20 dB に収める。</summary>
    /// <exception cref="AudioMixerEditException">無いグループ、無い Snapshot、有限でない音量。</exception>
    public static AudioMixerData SetVolume(AudioMixerData data, long group, long snapshot, float volume)
    {
        GroupIndex(data, group);
        var index = SnapshotIndex(data, snapshot);
        // Math.Clamp は、数でない値をそのまま返す。
        if (!float.IsFinite(volume))
        {
            throw new AudioMixerEditException($"音量が有限の数でない: {volume}");
        }
        var snapshots = data.Snapshots.ToList();
        var volumes = new Dictionary<long, float>(snapshots[index].Volumes)
        {
            [group] = Math.Clamp(volume, AudioMixerSerializer.MinVolume, AudioMixerSerializer.MaxVolume),
        };
        snapshots[index] = snapshots[index] with { Volumes = volumes };
        return data with { Snapshots = snapshots };
    }

    /// <summary>再生の初めに使う Snapshot だけを変える。エディタで編集中の Snapshot は変えない。</summary>
    /// <param name="snapshot">Snapshot のドキュメントの fileID。</param>
    /// <exception cref="AudioMixerEditException">data に、その fileID の Snapshot が無いとき。</exception>
    public static AudioMixerData SetStartSnapshot(AudioMixerData data, long snapshot)
    {
        SnapshotIndex(data, snapshot);
        return data with { StartSnapshot = snapshot };
    }

    /// <exception cref="AudioMixerEditException">無いグループ。</exception>
    public static AudioMixerData SetMute(AudioMixerData data, long group, bool isMuted)
    {
        return SetGroup(data, group, item => item with { IsMuted = isMuted });
    }

    /// <exception cref="AudioMixerEditException">無いグループ。</exception>
    public static AudioMixerData SetSolo(AudioMixerData data, long group, bool isSolo)
    {
        return SetGroup(data, group, item => item with { IsSolo = isSolo });
    }

    /// <summary>この値は読み書きするだけで、音は変わらない。</summary>
    /// <exception cref="AudioMixerEditException">無いグループ。</exception>
    public static AudioMixerData SetBypass(AudioMixerData data, long group, bool isBypassed)
    {
        return SetGroup(data, group, item => item with { IsBypassed = isBypassed });
    }

    private static AudioMixerData SetGroup(AudioMixerData data, long group, Func<AudioMixerGroupData, AudioMixerGroupData> change)
    {
        var index = GroupIndex(data, group);
        var groups = data.Groups.ToList();
        groups[index] = change(groups[index]);
        return data with { Groups = groups };
    }

    private static int GroupIndex(AudioMixerData data, long group)
    {
        var index = data.Groups.ToList().FindIndex(item => item.FileId == group);
        return index >= 0 ? index : throw new AudioMixerEditException($"グループが無い: {group}");
    }

    private static int SnapshotIndex(AudioMixerData data, long snapshot)
    {
        var index = data.Snapshots.ToList().FindIndex(item => item.FileId == snapshot);
        return index >= 0 ? index : throw new AudioMixerEditException($"Snapshot が無い: {snapshot}");
    }
}

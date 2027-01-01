namespace SDEngine.Editor.Core.Assets;

/// <summary>Audio Mixer の編集が受け付けられない（無いグループ、無い Snapshot、有限でない音量）。</summary>
public sealed class AudioMixerEditException(string message) : Exception(message);

/// <summary>Audio Mixer の値の編集。どれも元の値を変えずに、新しい値を返す。グループと Snapshot は fileID で指す。</summary>
public static class AudioMixerEdit
{
    public const string NewGroupName = "New Group";
    public const string NewSnapshotName = "New Snapshot";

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


    /// <summary>
    /// エディタで選んでいる Snapshot の fileID。<c>m_TargetSnapshot</c> が指すもの。指す先が無ければ、初めに使う Snapshot。
    /// それも無ければ、並びの初め。
    /// </summary>
    public static long SelectedSnapshot(AudioMixerData data)
    {
        foreach (var candidate in new[] { data.TargetSnapshot, data.StartSnapshot })
        {
            if (data.Snapshots.Any(snapshot => snapshot.FileId == candidate))
            {
                return candidate;
            }
        }
        return data.Snapshots[0].FileId;
    }

    /// <summary>親の子の終わりに足す。音量は 0 dB（どの Snapshot にも鍵を足さない）。同じ名前があってもよい。</summary>
    /// <exception cref="AudioMixerEditException">無い親。</exception>
    public static AudioMixerData AddGroup(AudioMixerData data, long parent, AudioMixerNewGroup created)
    {
        var groups = data.Groups.ToList();
        var added = new AudioMixerGroupData
        {
            FileId = created.FileId,
            Name = NewGroupName,
            Parent = parent,
            VolumeGuid = created.VolumeGuid,
            Created = created,
            // 新しいグループのドキュメントは、音量を掛ける位置だけを持つ。
            Effects = [new AudioMixerEffectData { FileId = created.AttenuationFileId, TypeName = AudioMixerEffectTypes.Attenuation }],
        };
        groups.Insert(GroupIndex(data, parent) + Subtree(groups, parent).Count, added);
        return data with { Groups = groups };
    }

    /// <summary>子孫と、その音量の値と名前も消す。その中の加工の値と名前も消す。</summary>
    /// <exception cref="AudioMixerEditException">無いグループ、Master。</exception>
    public static AudioMixerData RemoveGroup(AudioMixerData data, long group)
    {
        RequireNotMaster(data, group);
        var removed = Subtree(data.Groups, group);
        var effects = data.Groups.Where(item => removed.Contains(item.FileId)).SelectMany(item => item.Effects);
        var cleaned = AudioMixerEffectEdit.WithoutEffectValues(data, effects);
        return cleaned with
        {
            Groups = data.Groups.Where(item => !removed.Contains(item.FileId)).ToList(),
            Snapshots = cleaned.Snapshots
                .Select(snapshot => snapshot.Volumes.Keys.Any(removed.Contains)
                    ? snapshot with { Volumes = snapshot.Volumes.Where(pair => !removed.Contains(pair.Key)).ToDictionary() }
                    : snapshot)
                .ToList(),
            ExposedParameters = cleaned.ExposedParameters
                .Where(parameter => parameter.Group is not { } owner || !removed.Contains(owner))
                .ToList(),
        };
    }

    /// <summary>同じ名前を許す（グループは fileID で引くため）。</summary>
    /// <exception cref="AudioMixerEditException">無いグループ、空の名前。</exception>
    public static AudioMixerData RenameGroup(AudioMixerData data, long group, string name)
    {
        var index = GroupIndex(data, group);
        RequireName(name);
        return data.Groups[index].Name == name ? data : SetGroup(data, group, item => item with { Name = name });
    }

    /// <summary>子孫と一緒に、新しい親の子の終わりに移す。</summary>
    /// <exception cref="AudioMixerEditException">無いグループ、Master、自分と子孫への移動。</exception>
    public static AudioMixerData SetParent(AudioMixerData data, long group, long parent)
    {
        RequireNotMaster(data, group);
        GroupIndex(data, parent);
        var moved = Subtree(data.Groups, group);
        if (moved.Contains(parent))
        {
            throw new AudioMixerEditException($"自分と子孫は親にできない: {group} -> {parent}");
        }
        var block = data.Groups.Where(item => moved.Contains(item.FileId))
            .Select(item => item.FileId == group ? item with { Parent = parent } : item)
            .ToList();
        var groups = data.Groups.Where(item => !moved.Contains(item.FileId)).ToList();
        groups.InsertRange(groups.FindIndex(item => item.FileId == parent) + Subtree(groups, parent).Count, block);
        return groups.SequenceEqual(data.Groups) ? data : data with { Groups = groups };
    }

    /// <summary>選んでいる Snapshot の写しを、並びの終わりに足す。選ぶ Snapshot は変えない。</summary>
    public static AudioMixerData AddSnapshot(AudioMixerData data, AudioMixerNewSnapshot created)
    {
        var source = data.Snapshots[SnapshotIndex(data, SelectedSnapshot(data))];
        var copy = source with
        {
            FileId = created.FileId,
            Name = AssetNaming.MakeUnique(NewSnapshotName, string.Empty, name => data.Snapshots.Any(snapshot => snapshot.Name == name)),
            Created = created,
            // 足した Snapshot はファイルにドキュメントが無いので、その元まで辿った番号を持つ。
            CopiedFrom = source.Created is null ? source.FileId : source.CopiedFrom,
        };
        return data with { Snapshots = [.. data.Snapshots, copy] };
    }

    /// <summary>初めに使うものか、選んでいるものを消したら、残った初めのものに替える。</summary>
    /// <exception cref="AudioMixerEditException">無い Snapshot、最後の 1 つ。</exception>
    public static AudioMixerData RemoveSnapshot(AudioMixerData data, long snapshot)
    {
        SnapshotIndex(data, snapshot);
        if (data.Snapshots.Count == 1)
        {
            throw new AudioMixerEditException("最後の Snapshot は消せない");
        }
        var snapshots = data.Snapshots.Where(item => item.FileId != snapshot).ToList();
        return data with
        {
            Snapshots = snapshots,
            StartSnapshot = data.StartSnapshot == snapshot ? snapshots[0].FileId : data.StartSnapshot,
            TargetSnapshot = data.TargetSnapshot == snapshot ? snapshots[0].FileId : data.TargetSnapshot,
        };
    }

    /// <exception cref="AudioMixerEditException">無い Snapshot、空の名前、ほかの Snapshot と同じ名前（スクリプトが名前で引くため）。</exception>
    public static AudioMixerData RenameSnapshot(AudioMixerData data, long snapshot, string name)
    {
        var index = SnapshotIndex(data, snapshot);
        RequireName(name);
        if (data.Snapshots[index].Name == name)
        {
            return data;
        }
        if (data.Snapshots.Any(item => item.Name == name))
        {
            throw new AudioMixerEditException($"同じ名前の Snapshot がある: {name}");
        }
        var snapshots = data.Snapshots.ToList();
        snapshots[index] = snapshots[index] with { Name = name };
        return data with { Snapshots = snapshots };
    }

    /// <summary>エディタで編集する Snapshot を替える。</summary>
    /// <exception cref="AudioMixerEditException">無い Snapshot。</exception>
    public static AudioMixerData SelectSnapshot(AudioMixerData data, long snapshot)
    {
        SnapshotIndex(data, snapshot);
        return data.TargetSnapshot == snapshot ? data : data with { TargetSnapshot = snapshot };
    }

    /// <summary>グループの音量に名前を付ける。名前は <c>&lt;グループの名前&gt;Volume</c>。重なれば番号を付ける。</summary>
    /// <exception cref="AudioMixerEditException">無いグループ、すでに名前のあるグループ。</exception>
    public static AudioMixerData ExposeVolume(AudioMixerData data, long group)
    {
        var owner = data.Groups[GroupIndex(data, group)];
        if (data.ExposedParameters.Any(parameter => parameter.Group == group))
        {
            throw new AudioMixerEditException($"音量には、すでに名前がある: {group}");
        }
        var name = AssetNaming.MakeUnique(
            owner.Name + "Volume", string.Empty, candidate => data.ExposedParameters.Any(parameter => parameter.Name == candidate));
        return data with { ExposedParameters = [.. data.ExposedParameters, new AudioMixerExposedParameter { Name = name, Group = group }] };
    }

    /// <param name="index"><see cref="AudioMixerData.ExposedParameters"/> の添字。同じ名前が 2 つあっても、選んだほうだけを変える。</param>
    /// <exception cref="AudioMixerEditException">範囲の外、音量でも加工の項目でもないもの、空の名前、ほかの項目と同じ名前。</exception>
    public static AudioMixerData RenameExposed(AudioMixerData data, int index, string newName)
    {
        RequireExposed(data, index);
        RequireName(newName);
        if (data.ExposedParameters[index].Name == newName)
        {
            return data;
        }
        // 画面に出さない項目も、同じ一覧の中で名前で引かれる。
        if (data.ExposedParameters.Any(parameter => parameter.Name == newName))
        {
            throw new AudioMixerEditException($"同じ名前の項目がある: {newName}");
        }
        var parameters = data.ExposedParameters.ToList();
        parameters[index] = parameters[index] with { Name = newName };
        return data with { ExposedParameters = parameters };
    }

    /// <param name="index"><see cref="AudioMixerData.ExposedParameters"/> の添字。</param>
    /// <exception cref="AudioMixerEditException">範囲の外、音量でも加工の項目でもないもの。</exception>
    public static AudioMixerData Unexpose(AudioMixerData data, int index)
    {
        RequireExposed(data, index);
        var parameters = data.ExposedParameters.ToList();
        parameters.RemoveAt(index);
        return data with { ExposedParameters = parameters };
    }

    /// <summary>グループと、その子孫の fileID。</summary>
    public static IReadOnlySet<long> Subtree(IReadOnlyList<AudioMixerGroupData> groups, long group)
    {
        // 親はいつも子より前にあるので、1 回の走査で足りる。
        var found = new HashSet<long> { group };
        foreach (var item in groups)
        {
            if (item.Parent is { } parent && found.Contains(parent))
            {
                found.Add(item.FileId);
            }
        }
        return found;
    }

    private static void RequireNotMaster(AudioMixerData data, long group)
    {
        if (GroupIndex(data, group) == 0)
        {
            throw new AudioMixerEditException("Master は消せず、親も変えられない");
        }
    }

    private static void RequireName(string name)
    {
        if (name.Length == 0)
        {
            throw new AudioMixerEditException("名前が空");
        }
    }

    private static void RequireExposed(AudioMixerData data, int index)
    {
        if (index < 0 || index >= data.ExposedParameters.Count || data.ExposedParameters[index] is { Group: null, EffectParameterGuid: null })
        {
            throw new AudioMixerEditException($"名前を付けた項目が無い: {index}");
        }
    }

    private static AudioMixerData SetGroup(AudioMixerData data, long group, Func<AudioMixerGroupData, AudioMixerGroupData> change)
    {
        var index = GroupIndex(data, group);
        var groups = data.Groups.ToList();
        groups[index] = change(groups[index]);
        return data with { Groups = groups };
    }

    internal static int GroupIndex(AudioMixerData data, long group)
    {
        var index = data.Groups.ToList().FindIndex(item => item.FileId == group);
        return index >= 0 ? index : throw new AudioMixerEditException($"グループが無い: {group}");
    }

    internal static int SnapshotIndex(AudioMixerData data, long snapshot)
    {
        var index = data.Snapshots.ToList().FindIndex(item => item.FileId == snapshot);
        return index >= 0 ? index : throw new AudioMixerEditException($"Snapshot が無い: {snapshot}");
    }
}

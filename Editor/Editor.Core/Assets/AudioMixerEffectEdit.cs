namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Audio Mixer の加工の編集。どれも元の値を変えずに、新しい値を返す。何も変わらなければ、渡された値をそのまま返す。
/// グループ、加工、Snapshot は fileID で指す。
/// </summary>
public static class AudioMixerEffectEdit
{
    /// <summary>グループの並びの終わりに足す。値は既定値（どの Snapshot にも鍵を足さない）。</summary>
    /// <exception cref="AudioMixerEditException">無いグループ、足せない種類（知らない加工、Attenuation）。</exception>
    public static AudioMixerData AddEffect(AudioMixerData data, long group, AudioMixerNewEffect created)
    {
        if (AudioMixerEffectTypes.Find(created.TypeName) is null)
        {
            throw new AudioMixerEditException($"足せない加工: {created.TypeName}");
        }
        var added = new AudioMixerEffectData
        {
            FileId = created.FileId,
            TypeName = created.TypeName,
            ParameterGuids = created.ParameterGuids,
            Created = created,
        };
        return SetEffects(data, AudioMixerEdit.GroupIndex(data, group), effects => effects.Add(added));
    }

    /// <summary>加工と、その値と、項目に付けた名前を消す。</summary>
    /// <exception cref="AudioMixerEditException">無い加工、Attenuation。</exception>
    public static AudioMixerData RemoveEffect(AudioMixerData data, long effect)
    {
        var (group, index) = Find(data, effect);
        if (data.Groups[group].Effects[index].TypeName == AudioMixerEffectTypes.Attenuation)
        {
            throw new AudioMixerEditException("Attenuation は消せない");
        }
        return WithoutEffectValues(
            SetEffects(data, group, effects => effects.RemoveAt(index)), [data.Groups[group].Effects[index]]);
    }

    /// <param name="index">動かしたあとの、グループの中の添字。</param>
    /// <exception cref="AudioMixerEditException">無い加工、範囲の外の添字。</exception>
    public static AudioMixerData MoveEffect(AudioMixerData data, long effect, int index)
    {
        var (group, from) = Find(data, effect);
        if (index < 0 || index >= data.Groups[group].Effects.Count)
        {
            throw new AudioMixerEditException($"加工の位置が範囲の外: {index}");
        }
        return index == from
            ? data
            : SetEffects(data, group, effects =>
            {
                var moved = effects[from];
                effects.RemoveAt(from);
                effects.Insert(index, moved);
            });
    }

    /// <exception cref="AudioMixerEditException">無い加工、掛けない加工（Attenuation、知らない加工）。</exception>
    public static AudioMixerData SetEffectBypass(AudioMixerData data, long effect, bool isBypassed)
    {
        var (group, index) = Find(data, effect);
        var found = data.Groups[group].Effects[index];
        if (AudioMixerEffectTypes.Find(found.TypeName) is null)
        {
            throw new AudioMixerEditException($"Bypass を変えられない加工: {found.TypeName}");
        }
        return found.IsBypassed == isBypassed
            ? data
            : SetEffects(data, group, effects => effects[index] = found with { IsBypassed = isBypassed });
    }

    /// <summary>渡された Snapshot の値だけを変える。値は、項目の範囲に収める。</summary>
    /// <param name="value">ファイルの値（割合は 0〜1）。</param>
    /// <exception cref="AudioMixerEditException">無い加工、無い Snapshot、変えられない項目、有限でない値。</exception>
    public static AudioMixerData SetEffectValue(AudioMixerData data, long effect, string parameter, long snapshot, float value)
    {
        var (guid, info) = FindParameter(data, effect, parameter);
        var index = AudioMixerEdit.SnapshotIndex(data, snapshot);
        // Math.Clamp は、数でない値をそのまま返す。
        if (!float.IsFinite(value))
        {
            throw new AudioMixerEditException($"値が有限の数でない: {value}");
        }
        var clamped = Math.Clamp(value, info.Min, info.Max);
        // 鍵の無い既定値に同じ値を入れても、鳴り方は変わらない。ファイルに鍵を足さない。
        if (data.Snapshots[index].EffectValues.GetValueOrDefault(guid, info.Default) == clamped)
        {
            return data;
        }
        var snapshots = data.Snapshots.ToList();
        snapshots[index] = snapshots[index] with
        {
            EffectValues = new Dictionary<string, float>(snapshots[index].EffectValues) { [guid] = clamped },
        };
        return data with { Snapshots = snapshots };
    }

    /// <summary>
    /// 加工の項目に名前を付ける。名前は <c>&lt;グループの名前&gt;&lt;加工の名前&gt;&lt;項目の名前&gt;</c> から空白を除いたもの。重なれば番号を付ける。
    /// </summary>
    /// <exception cref="AudioMixerEditException">無い加工、変えられない項目、すでに名前のある項目。</exception>
    public static AudioMixerData ExposeEffectParameter(AudioMixerData data, long effect, string parameter)
    {
        var (guid, _) = FindParameter(data, effect, parameter);
        if (data.ExposedParameters.Any(exposed => exposed.EffectParameterGuid == guid))
        {
            throw new AudioMixerEditException($"項目には、すでに名前がある: {parameter}");
        }
        var (group, index) = Find(data, effect);
        var name = AssetNaming.MakeUnique(
            (data.Groups[group].Name + data.Groups[group].Effects[index].TypeName + parameter).Replace(" ", string.Empty, StringComparison.Ordinal),
            string.Empty, candidate => data.ExposedParameters.Any(exposed => exposed.Name == candidate));
        return data with
        {
            ExposedParameters = [.. data.ExposedParameters, new AudioMixerExposedParameter { Name = name, EffectParameterGuid = guid }],
        };
    }

    /// <summary>消した加工の値と、項目に付けた名前を除く。</summary>
    internal static AudioMixerData WithoutEffectValues(AudioMixerData data, IEnumerable<AudioMixerEffectData> removed)
    {
        var guids = removed.SelectMany(effect => effect.ParameterGuids.Values).ToHashSet(StringComparer.Ordinal);
        return data with
        {
            Snapshots = data.Snapshots
                .Select(snapshot => snapshot.EffectValues.Keys.Any(guids.Contains)
                    ? snapshot with { EffectValues = snapshot.EffectValues.Where(pair => !guids.Contains(pair.Key)).ToDictionary() }
                    : snapshot)
                .ToList(),
            ExposedParameters = data.ExposedParameters
                .Where(parameter => parameter.EffectParameterGuid is not { } guid || !guids.Contains(guid))
                .ToList(),
        };
    }

    // 鍵の無い項目は、Snapshot に値を書けず、名前も付けられない。
    private static (string Guid, AudioMixerParameterInfo Info) FindParameter(AudioMixerData data, long effect, string parameter)
    {
        var (group, index) = Find(data, effect);
        var found = data.Groups[group].Effects[index];
        return AudioMixerEffectTypes.FindShown(found.TypeName, parameter) is { } info && found.ParameterGuids.TryGetValue(parameter, out var guid)
            ? (guid, info)
            : throw new AudioMixerEditException($"変えられない項目: {found.TypeName} の {parameter}");
    }

    private static (int Group, int Index) Find(AudioMixerData data, long effect)
    {
        for (var group = 0; group < data.Groups.Count; group++)
        {
            var index = data.Groups[group].Effects.ToList().FindIndex(item => item.FileId == effect);
            if (index >= 0)
            {
                return (group, index);
            }
        }
        throw new AudioMixerEditException($"加工が無い: {effect}");
    }

    private static AudioMixerData SetEffects(AudioMixerData data, int group, Action<List<AudioMixerEffectData>> change)
    {
        var effects = data.Groups[group].Effects.ToList();
        change(effects);
        var groups = data.Groups.ToList();
        groups[group] = groups[group] with { Effects = effects };
        return data with { Groups = groups };
    }
}

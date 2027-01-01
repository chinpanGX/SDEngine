using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Audio Mixer のグループ 1 つ。Mute、Solo、Bypass は、Snapshot ではなくグループが持つ。</summary>
public sealed record AudioMixerGroupData
{
    public required long FileId { get; init; }

    public string Name { get; init; } = string.Empty;

    /// <summary>親の fileID。Master は null。</summary>
    public long? Parent { get; init; }

    public bool IsMuted { get; init; }

    public bool IsSolo { get; init; }

    public bool IsBypassed { get; init; }

    /// <summary><c>m_Volume</c> の GUID。Snapshot と名前を付けた音量の、ファイルの中の鍵。</summary>
    public required string VolumeGuid { get; init; }

    /// <summary>エディタで足したグループだけが持つ。読んだものでは null。</summary>
    public AudioMixerNewGroup? Created { get; init; }

    /// <summary>掛ける順。音量を掛ける位置（Attenuation）と、知らない加工も入る。</summary>
    public IReadOnlyList<AudioMixerEffectData> Effects { get; init; } = [];

    // 並びの == は、中身でなく、同じ入れ物かを見る。読み直した値と比べられるように、中身で比べる。
    public bool Equals(AudioMixerGroupData? other)
    {
        return other is not null && FileId == other.FileId && Name == other.Name && Parent == other.Parent
            && IsMuted == other.IsMuted && IsSolo == other.IsSolo && IsBypassed == other.IsBypassed
            && VolumeGuid == other.VolumeGuid && Equals(Created, other.Created) && Effects.SequenceEqual(other.Effects);
    }

    public override int GetHashCode()
    {
        return HashCode.Combine(FileId, Name, Parent, VolumeGuid, Effects.Count);
    }
}

/// <summary>グループに並ぶ加工 1 つ。値は Snapshot が持つ。</summary>
public sealed record AudioMixerEffectData
{
    public required long FileId { get; init; }

    /// <summary><c>m_EffectName</c>。Attenuation と、知らない加工も持つ。</summary>
    public string TypeName { get; init; } = string.Empty;

    public bool IsBypassed { get; init; }

    /// <summary>項目の名前ごとの、ファイルの中の鍵（<c>m_GUID</c>）。知っている加工の、知っている項目だけ。</summary>
    public IReadOnlyDictionary<string, string> ParameterGuids { get; init; } = new Dictionary<string, string>();

    /// <summary>エディタで足した加工だけが持つ。</summary>
    public AudioMixerNewEffect? Created { get; init; }

    // 辞書の == は、中身でなく、同じ入れ物かを見る。
    public bool Equals(AudioMixerEffectData? other)
    {
        return other is not null && FileId == other.FileId && TypeName == other.TypeName && IsBypassed == other.IsBypassed
            && Equals(Created, other.Created) && ParameterGuids.Count == other.ParameterGuids.Count
            && ParameterGuids.All(pair => other.ParameterGuids.GetValueOrDefault(pair.Key) == pair.Value);
    }

    public override int GetHashCode()
    {
        return HashCode.Combine(FileId, TypeName, IsBypassed, ParameterGuids.Count);
    }
}

/// <summary>エディタで足した加工の、ファイルの中の番号と GUID。</summary>
public sealed record AudioMixerNewEffect(
    long FileId, string TypeName, string EffectGuid, string MixLevelGuid, IReadOnlyDictionary<string, string> ParameterGuids);

/// <summary>エディタで足したグループの、ファイルの中の番号と GUID。GUID は、どれも 32 桁の小文字の 16 進。</summary>
public sealed record AudioMixerNewGroup(
    long FileId, long AttenuationFileId, string GroupGuid, string VolumeGuid, string PitchGuid, string EffectGuid, string MixLevelGuid);

/// <summary>エディタで足した Snapshot の、ファイルの中の番号と GUID。</summary>
public sealed record AudioMixerNewSnapshot(long FileId, string SnapshotGuid);

/// <summary>Audio Mixer の Snapshot 1 つ。グループごとの音量を持つ。</summary>
public sealed record AudioMixerSnapshotData
{
    public required long FileId { get; init; }

    public string Name { get; init; } = string.Empty;

    /// <summary>グループの fileID ごとの音量（dB）。-80〜20 に収めてある。無い鍵は 0 dB。</summary>
    public IReadOnlyDictionary<long, float> Volumes { get; init; } = new Dictionary<long, float>();

    /// <summary>
    /// 加工の項目の鍵（<c>m_GUID</c>）ごとの値。無い鍵は既定値。知っている加工の、画面に出す項目だけを持つ。
    /// 範囲の外の値も、読んだまま持つ（収めるのは、編集したときと鳴らすとき）。
    /// </summary>
    public IReadOnlyDictionary<string, float> EffectValues { get; init; } = new Dictionary<string, float>();

    /// <summary>エディタで足した Snapshot だけが持つ。読んだものでは null。</summary>
    public AudioMixerNewSnapshot? Created { get; init; }

    /// <summary>写しの元の、読んだ Snapshot の fileID。足した Snapshot を写したときは、その CopiedFrom を引き継ぐ。</summary>
    public long? CopiedFrom { get; init; }
}

/// <summary>スクリプトから名前で変えられる値。</summary>
public sealed record AudioMixerExposedParameter
{
    public string Name { get; init; } = string.Empty;

    /// <summary>グループの fileID。どのグループの音量でもないものは null。</summary>
    public long? Group { get; init; }

    /// <summary>知っている加工の、画面に出す項目なら、その <c>m_GUID</c>。ほかは null。</summary>
    public string? EffectParameterGuid { get; init; }

    /// <summary>読んだ要素の木。新しく作った値では null。</summary>
    internal YamlNode? Source { get; init; }
}

/// <summary>Audio Mixer（<c>.mixer</c>）の値。不変で、編集は値ごと入れ替える。</summary>
public sealed record AudioMixerData
{
    /// <summary>0 番は Master。親は、いつも子より前。並びは C++ の groups と同じ。</summary>
    public IReadOnlyList<AudioMixerGroupData> Groups { get; init; } = [];

    /// <summary>1 つ以上。</summary>
    public IReadOnlyList<AudioMixerSnapshotData> Snapshots { get; init; } = [];

    /// <summary><c>m_StartSnapshot</c> の fileID。無い Snapshot を指す番号も、そのまま持つ。</summary>
    public long StartSnapshot { get; init; }

    /// <summary><c>m_TargetSnapshot</c> の fileID。エディタで選んでいる Snapshot。決まりは StartSnapshot と同じ。</summary>
    public long TargetSnapshot { get; init; }

    public IReadOnlyList<AudioMixerExposedParameter> ExposedParameters { get; init; } = [];
}

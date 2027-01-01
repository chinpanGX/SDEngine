using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// メモリ上の Audio Mixer（<c>.mixer</c>）。値に入れない項目とドキュメント（加工、外した子、音量でない値）は、
/// 読んだ木のまま持ち、書き戻す。
/// </summary>
public sealed class AudioMixerDocument : SettingsAssetDocument<AudioMixerData>
{
    // 新しいファイルも文字列から読んで作るので、読む側だけが作る。
    internal AudioMixerDocument(string? path, AudioMixerData data, List<SceneYaml.Document> source)
        : base(path, data)
    {
        Source = source;
        ReadData = data;
    }

    public AudioMixerData Data => Value;

    /// <summary>読んだドキュメント。ファイルの中の順。</summary>
    internal List<SceneYaml.Document> Source { get; private set; }

    /// <summary>読んだときの値。書くときに、今の値と比べて、消したものと木の変更を決める。</summary>
    internal AudioMixerData ReadData { get; private set; }

    /// <summary>
    /// 読んだ木ごと中身を入れ替える（外部の変更の取り込みと、その Undo）。
    /// 値だけを替えると、書くときに古い木と比べて、外部で足したものを消してしまう。
    /// </summary>
    internal void Load(AudioMixerData data, List<SceneYaml.Document> source, AudioMixerData readData, int revisionDelta)
    {
        // 値が変わった知らせの受け手が書き出しても合うように、木を先に替える。
        Source = source;
        ReadData = readData;
        Apply(data, revisionDelta);
    }

    /// <summary>
    /// 新しいグループの番号と GUID。番号は、文書の中のどの番号とも、互いにも重ならない。
    /// 編集のコマンドを作る前に 1 回だけ呼び、結果を値に持たせる（Redo と保存のたびに変わらないようにするため）。
    /// </summary>
    public AudioMixerNewGroup NewGroup()
    {
        var used = UsedFileIds();
        var group = NewFileId(used);
        return new AudioMixerNewGroup(group, NewFileId(used), NewGuid(), NewGuid(), NewGuid(), NewGuid(), NewGuid());
    }

    /// <summary>新しい Snapshot の番号と GUID。決まりは <see cref="NewGroup"/> と同じ。</summary>
    public AudioMixerNewSnapshot NewSnapshot()
    {
        return new AudioMixerNewSnapshot(NewFileId(UsedFileIds()), NewGuid());
    }

    /// <summary>新しい加工の番号と GUID。決まりは <see cref="NewGroup"/> と同じ。</summary>
    /// <exception cref="ArgumentException">足せない種類（知らない加工、Attenuation）。</exception>
    public AudioMixerNewEffect NewEffect(string typeName)
    {
        var type = AudioMixerEffectTypes.Find(typeName) ?? throw new ArgumentException($"足せない加工: {typeName}", nameof(typeName));
        return new AudioMixerNewEffect(
            NewFileId(UsedFileIds()), typeName, NewGuid(), NewGuid(), type.Parameters.ToDictionary(info => info.Name, _ => NewGuid()));
    }

    private protected override string Label => "Audio Mixer";

    private protected override string Write()
    {
        return AudioMixerSerializer.Write(this);
    }

    private static string NewGuid()
    {
        return Guid.NewGuid().ToString("N");
    }

    private static long NewFileId(HashSet<long> used)
    {
        long id;
        do
        {
            id = Random.Shared.NextInt64(long.MinValue, long.MaxValue);
        }
        while (!used.Add(id));
        return id;
    }

    // 読んだ木の中の参照も入れる。中身の無い参照と同じ番号にすると、その参照が新しいものを指すため。
    private HashSet<long> UsedFileIds()
    {
        HashSet<long> used = [0, Data.StartSnapshot, Data.TargetSnapshot];
        foreach (var document in Source)
        {
            used.Add(document.FileId);
            AddReferences(used, document.Body);
        }
        foreach (var group in Data.Groups)
        {
            used.Add(group.FileId);
            used.Add(group.Created?.AttenuationFileId ?? 0);
            // 足した加工は、保存するまで読んだ木に無い。
            used.UnionWith(group.Effects.Select(effect => effect.FileId));
        }
        used.UnionWith(Data.Snapshots.Select(snapshot => snapshot.FileId));
        return used;
    }

    private static void AddReferences(HashSet<long> used, YamlNode node)
    {
        if (SceneYaml.TryFileId(node, out var id))
        {
            used.Add(id);
        }
        foreach (var child in node.Entries.Select(entry => entry.Value).Concat(node.Items))
        {
            AddReferences(used, child);
        }
    }
}

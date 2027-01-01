using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Audio Mixer のファイル（YAML）が読めない。</summary>
public sealed class AudioMixerException : Exception
{
    public AudioMixerException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// Audio Mixer（<c>.mixer</c>）の YAML の読み書き。形は Unity が書くものと同じ。
/// ランタイム側の LoadAudioMixer（Asset）が同じファイルを読む。読める値と読めない値の決まりは、C++ と同じにする
/// （違うと、エディタの表示と Runtime の動きが違うため）。知らない項目とドキュメントは、往復で残す。
/// </summary>
public static class AudioMixerSerializer
{
    /// <summary>参照と <c>.meta</c> が指す、ファイルの中の番号。</summary>
    public const long ControllerFileId = 24100000;

    /// <summary>グループの音量の範囲（dB）。外の値は、読むときも編集でも収める。</summary>
    public const float MinVolume = -80;
    public const float MaxVolume = 20;

    internal const int ControllerClassId = 241;
    internal const int GroupClassId = 243;
    internal const int SnapshotClassId = 245;

    /// <exception cref="AudioMixerException">ファイルの形が違う、値が読めないとき。</exception>
    public static AudioMixerDocument ReadFile(string path)
    {
        return Read(File.ReadAllText(path), path);
    }

    /// <exception cref="AudioMixerException">ファイルの形が違う、値が読めないとき。</exception>
    public static AudioMixerDocument Read(string yaml, string? path = null)
    {
        List<SceneYaml.Document> documents;
        try
        {
            documents = SceneYaml.SplitDocuments(yaml);
        }
        catch (SceneYamlException exception)
        {
            // 行番号の付いた文なので、文に行を足さずに移す。
            var prefix = $"{exception.Line} 行目: ";
            var message = exception.Message.StartsWith(prefix, StringComparison.Ordinal) ? exception.Message[prefix.Length..] : exception.Message;
            throw new AudioMixerException(message, exception.Line);
        }
        var byId = new Dictionary<long, SceneYaml.Document>();
        foreach (var document in documents)
        {
            if (!byId.TryAdd(document.FileId, document))
            {
                throw Error($"fileID が重なっている: {document.FileId}", document.Line);
            }
        }
        var controllers = documents.Where(document => document.ClassId == ControllerClassId).ToList();
        if (controllers.Count != 1)
        {
            throw Error($"AudioMixerController のドキュメントが 1 つでない（{controllers.Count}）", controllers.Count > 1 ? controllers[1].Line : 0);
        }
        var (line, body) = (controllers[0].Line, controllers[0].Body);
        var groups = ReadGroupTree(byId, ReadReference(body, "m_MasterGroup", line), line);

        var snapshots = new List<AudioMixerSnapshotData>();
        foreach (var element in ReadItems(body, "m_Snapshots", line))
        {
            var id = ParseReference(element, "m_Snapshots", line);
            if (Find(byId, id, SnapshotClassId) is { } snapshot && snapshots.All(read => read.FileId != id))
            {
                snapshots.Add(ReadSnapshot(snapshot, groups));
            }
        }
        if (snapshots.Count == 0)
        {
            throw Error("m_Snapshots が指す AudioMixerSnapshotController が 1 つも無い", line);
        }

        var data = new AudioMixerData
        {
            Groups = groups,
            Snapshots = snapshots,
            StartSnapshot = ReadReference(body, "m_StartSnapshot", line),
            TargetSnapshot = ReadReference(body, "m_TargetSnapshot", line),
            ExposedParameters = ReadMaps(body, "m_ExposedParameters", line).Select(node => ReadExposed(node, groups, line)).ToList(),
        };
        return new AudioMixerDocument(path, data, documents);
    }

    /// <summary>グループを、<see cref="AudioMixerData.Groups"/> の順に返す。Type は "AudioMixerGroup"。</summary>
    /// <exception cref="AudioMixerException">ファイルの形が違う、値が読めないとき。</exception>
    public static IReadOnlyList<MetaSubAsset> ReadGroups(string yaml)
    {
        return Read(yaml).Data.Groups.Select(group => new MetaSubAsset("AudioMixerGroup", group.Name, group.FileId)).ToList();
    }

    /// <summary>読んだ木の写しを作り、値に入れた項目のうち、変わったものだけを差し替える。元の木は変えない。</summary>
    public static string Write(AudioMixerDocument document)
    {
        var data = document.Data;
        var groups = data.Groups.ToDictionary(group => group.FileId);
        var snapshots = data.Snapshots.ToDictionary(snapshot => snapshot.FileId);
        var builder = new StringBuilder("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n");
        foreach (var source in document.Source)
        {
            var body = YamlNode.Map(false);
            body.Entries.AddRange(source.Body.Entries);
            if (source.ClassId == ControllerClassId)
            {
                SetReference(body, "m_StartSnapshot", data.StartSnapshot);
                SetReference(body, "m_TargetSnapshot", data.TargetSnapshot);
                var exposed = YamlNode.Seq(false);
                exposed.Items.AddRange(data.ExposedParameters.Select(parameter => Exposed(parameter, groups)));
                Set(body, "m_ExposedParameters", exposed);
            }
            else if (source.ClassId == GroupClassId && groups.TryGetValue(source.FileId, out var group))
            {
                SetScalar(body, "m_Name", Text(group.Name));
                SetScalar(body, "m_Mute", Flag(group.IsMuted));
                SetScalar(body, "m_Solo", Flag(group.IsSolo));
                SetScalar(body, "m_BypassEffects", Flag(group.IsBypassed));
            }
            else if (source.ClassId == SnapshotClassId && snapshots.TryGetValue(source.FileId, out var snapshot))
            {
                SetScalar(body, "m_Name", Text(snapshot.Name));
                SetVolumes(body, snapshot, data.Groups);
            }
            builder.Append(CultureInfo.InvariantCulture, $"--- !u!{source.ClassId} &{source.FileId}{(source.Stripped ? " stripped" : "")}\n");
            // Unity が書いたファイルは、空の値を引用符なしで持つ。触っていない行を、保存で変えない。
            YamlTree.EmitEntries(builder, [new(source.TopKey, body)], 0, keepBareEmpty: true);
        }
        return builder.ToString();
    }

    // Master から、m_Children の順に、深さを先に回る。無い子、2 つ目の親から指された子、輪になる子は外す。
    private static List<AudioMixerGroupData> ReadGroupTree(Dictionary<long, SceneYaml.Document> byId, long masterId, int line)
    {
        if (Find(byId, masterId, GroupClassId) is not { } master)
        {
            throw Error($"m_MasterGroup: fileID {masterId} の AudioMixerGroupController が無い", line);
        }
        var groups = new List<AudioMixerGroupData>();
        var visited = new HashSet<long>();
        // 深い木でも止まらないよう、再帰を使わない。
        var pending = new Stack<(SceneYaml.Document Document, long? Parent)>();
        pending.Push((master, null));
        while (pending.Count > 0)
        {
            var (document, parent) = pending.Pop();
            if (!visited.Add(document.FileId))
            {
                continue;
            }
            groups.Add(new AudioMixerGroupData
            {
                FileId = document.FileId,
                Name = ReadText(document.Body, "m_Name", document.Line),
                Parent = parent,
                IsMuted = ReadBool(document.Body, "m_Mute", document.Line),
                IsSolo = ReadBool(document.Body, "m_Solo", document.Line),
                IsBypassed = ReadBool(document.Body, "m_BypassEffects", document.Line),
                VolumeGuid = ReadText(document.Body, "m_Volume", document.Line),
            });
            var children = ReadItems(document.Body, "m_Children", document.Line);
            for (var index = children.Count - 1; index >= 0; index--)
            {
                if (Find(byId, ParseReference(children[index], "m_Children", document.Line), GroupClassId) is { } child)
                {
                    pending.Push((child, document.FileId));
                }
            }
        }
        return groups;
    }

    private static AudioMixerSnapshotData ReadSnapshot(SceneYaml.Document document, List<AudioMixerGroupData> groups)
    {
        var (line, body) = (document.Line, document.Body);
        var values = body.Get("m_FloatValues") switch
        {
            null or { Kind: YamlNodeKind.Scalar, Text.Length: 0 } => null,
            { Kind: YamlNodeKind.Map } node => node,
            _ => throw Error("m_FloatValues が辞書でない", line),
        };
        var volumes = new Dictionary<long, float>();
        foreach (var group in groups)
        {
            if (values is null || group.VolumeGuid.Length == 0 || values.Get(group.VolumeGuid) is null)
            {
                continue;
            }
            var volume = SettingsAssetYaml.ReadFloat(values, group.VolumeGuid, 0, line, Error);
            if (!float.IsFinite(volume))
            {
                throw Error($"m_FloatValues の {group.VolumeGuid} が有限の数でない", line);
            }
            volumes[group.FileId] = Math.Clamp(volume, MinVolume, MaxVolume);
        }
        return new AudioMixerSnapshotData { FileId = document.FileId, Name = ReadText(body, "m_Name", line), Volumes = volumes };
    }

    private static AudioMixerExposedParameter ReadExposed(YamlNode node, List<AudioMixerGroupData> groups, int line)
    {
        var guid = ReadText(node, "guid", line);
        return new AudioMixerExposedParameter
        {
            Name = ReadText(node, "name", line),
            Group = guid.Length == 0 ? null : groups.Find(group => group.VolumeGuid == guid)?.FileId,
            Source = node,
        };
    }

    private static SceneYaml.Document? Find(Dictionary<long, SceneYaml.Document> byId, long fileId, int classId)
    {
        return fileId != 0 && byId.TryGetValue(fileId, out var document) && document.ClassId == classId ? document : null;
    }

    private static List<YamlNode> ReadItems(YamlNode map, string key, int line)
    {
        return map.Get(key) switch
        {
            null or { Kind: YamlNodeKind.Scalar, Text.Length: 0 } => [],
            { Kind: YamlNodeKind.Seq } node => node.Items,
            _ => throw Error($"{key} が並びでない", line),
        };
    }

    private static List<YamlNode> ReadMaps(YamlNode map, string key, int line)
    {
        var items = ReadItems(map, key, line);
        return items.All(item => item.Kind == YamlNodeKind.Map) ? items : throw Error($"{key} の要素が辞書でない", line);
    }

    private static long ReadReference(YamlNode map, string key, int line)
    {
        return map.Get(key) is null or { Kind: YamlNodeKind.Scalar, Text.Length: 0 } ? 0 : ParseReference(map.Get(key)!, key, line);
    }

    private static long ParseReference(YamlNode node, string key, int line)
    {
        // C++ の std::from_chars は、先頭の + を受けない。
        return SceneYaml.TryFileId(node, out var id) && !node.GetText("fileID")!.StartsWith('+')
            ? id
            : throw Error($"{key} が {{fileID: <整数>}} の形でない", line);
    }

    private static string ReadText(YamlNode map, string key, int line)
    {
        return SettingsAssetYaml.ReadText(map, key, line, Error) ?? string.Empty;
    }

    private static bool ReadBool(YamlNode map, string key, int line)
    {
        if (SettingsAssetYaml.ReadText(map, key, line, Error) is not { } text)
        {
            return false;
        }
        return !text.StartsWith('+') && int.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var value)
            ? value != 0
            : throw Error($"{key} が整数でない: {text}", line);
    }

    private static Exception Error(string message, int line)
    {
        return new AudioMixerException(message, line);
    }

    private static YamlNode Exposed(AudioMixerExposedParameter parameter, Dictionary<long, AudioMixerGroupData> groups)
    {
        // 読んだ木をそのまま渡すと、値がスカラーだけの辞書は 1 行で書かれる。Unity と同じ複数行にするため、写す。
        var node = YamlNode.Map(false);
        if (parameter.Source is null)
        {
            var guid = parameter.Group is { } group && groups.TryGetValue(group, out var found) ? found.VolumeGuid : string.Empty;
            node.Entries.Add(new("guid", YamlNode.Scalar(guid)));
        }
        else
        {
            node.Entries.AddRange(parameter.Source.Entries);
        }
        if (node.GetText("name") != parameter.Name)
        {
            Set(node, "name", Text(parameter.Name));
        }
        return node;
    }

    // Volumes にある鍵だけを書く。鍵の無いファイルが、往復で変わらないようにするため。
    private static void SetVolumes(YamlNode body, AudioMixerSnapshotData snapshot, IReadOnlyList<AudioMixerGroupData> groups)
    {
        var values = YamlNode.Map(false);
        values.Entries.AddRange(body.Get("m_FloatValues")?.Entries ?? []);
        foreach (var group in groups)
        {
            if (group.VolumeGuid.Length == 0 || !snapshot.Volumes.TryGetValue(group.FileId, out var volume))
            {
                continue;
            }
            // 同じ値は、読んだ書き方（-6.0 など）のまま残す。
            if (values.Get(group.VolumeGuid) is { Kind: YamlNodeKind.Scalar } old
                && float.TryParse(old.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out var oldVolume) && oldVolume == volume)
            {
                continue;
            }
            Set(values, group.VolumeGuid, YamlNode.Scalar(volume.ToString("R", CultureInfo.InvariantCulture)));
        }
        // 空のときは、読んだ {} のまま残す。中身があれば、Unity と同じ複数行で書く。
        if (values.Entries.Count > 0)
        {
            Set(body, "m_FloatValues", values);
        }
    }

    private static void SetReference(YamlNode map, string key, long fileId)
    {
        if (map.Get(key) is { } old && SceneYaml.TryFileId(old, out var oldId) && oldId == fileId)
        {
            return;
        }
        var node = YamlNode.Map(true);
        node.Entries.Add(new("fileID", YamlNode.Scalar(fileId.ToString(CultureInfo.InvariantCulture))));
        Set(map, key, node);
    }

    private static void SetScalar(YamlNode map, string key, YamlNode value)
    {
        if (map.Get(key) is not { Kind: YamlNodeKind.Scalar } old || old.Text != value.Text)
        {
            Set(map, key, value);
        }
    }

    private static void Set(YamlNode map, string key, YamlNode value)
    {
        var index = map.Entries.FindIndex(entry => entry.Key == key);
        if (index >= 0)
        {
            map.Entries[index] = new(key, value);
        }
        else
        {
            map.Entries.Add(new(key, value));
        }
    }

    // 引用符が無いと、- は並びの印に、Null は空の値に読まれる。
    private static YamlNode Text(string text)
    {
        return YamlNode.Scalar(text, quoted: text.StartsWith('-') || text.Equals("null", StringComparison.OrdinalIgnoreCase));
    }

    private static YamlNode Flag(bool value)
    {
        return YamlNode.Scalar(value ? "1" : "0");
    }
}

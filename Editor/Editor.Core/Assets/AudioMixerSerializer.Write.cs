using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

public static partial class AudioMixerSerializer
{
    private const int GuidLength = 32;

    /// <summary>
    /// 読んだ木の写しを作り、値に入れた項目のうち、変わったものだけを差し替える。元の木は変えない
    /// （Undo のあとに書いた文字列が、前と同じになるため）。
    /// エディタで足したグループと Snapshot はドキュメントを足し、消したものは書かない。
    /// </summary>
    public static string Write(AudioMixerDocument document)
    {
        var data = document.Data;
        var read = document.ReadData;
        var groups = data.Groups.ToDictionary(group => group.FileId);
        var snapshots = data.Snapshots.ToDictionary(snapshot => snapshot.FileId);
        var effects = data.Groups.SelectMany(group => group.Effects).ToDictionary(effect => effect.FileId);
        var readGroups = read.Groups.ToDictionary(group => group.FileId);
        var bySource = document.Source.ToDictionary(source => source.FileId);

        // 読んだときに値に入れたものだけを比べる。初めから値に入っていないドキュメントは、消したものにしない。
        var skipped = new HashSet<long>();
        var removedGuids = new HashSet<string>(StringComparer.Ordinal);
        foreach (var group in read.Groups.Where(group => !groups.ContainsKey(group.FileId)))
        {
            var source = bySource[group.FileId];
            skipped.Add(group.FileId);
            CollectGuids(removedGuids, source.Body);
            foreach (var effect in source.Body.Get("m_Effects")?.Items ?? [])
            {
                if (SceneYaml.TryFileId(effect, out var effectId) && bySource.TryGetValue(effectId, out var effectSource))
                {
                    skipped.Add(effectId);
                    CollectGuids(removedGuids, effectSource.Body);
                }
            }
        }
        // 残ったグループから消した加工。その値の鍵と名前も書かない。
        foreach (var effect in read.Groups.Where(group => groups.ContainsKey(group.FileId)).SelectMany(group => group.Effects)
            .Where(effect => !effects.ContainsKey(effect.FileId)))
        {
            skipped.Add(effect.FileId);
            CollectGuids(removedGuids, bySource[effect.FileId].Body);
        }
        skipped.UnionWith(read.Snapshots.Where(snapshot => !snapshots.ContainsKey(snapshot.FileId)).Select(snapshot => snapshot.FileId));

        var sources = document.Source.Where(source => !skipped.Contains(source.FileId)).ToList();
        var added = new List<SceneYaml.Document>();
        foreach (var group in data.Groups.Where(group => group.Created is not null && !bySource.ContainsKey(group.FileId)))
        {
            added.AddRange(SceneYaml.SplitDocuments(NewGroupYaml(group.Created!)));
        }
        foreach (var effect in effects.Values.Where(effect => effect.Created is not null && !bySource.ContainsKey(effect.FileId)))
        {
            added.AddRange(SceneYaml.SplitDocuments(NewEffectYaml(effect.Created!)));
        }
        foreach (var snapshot in data.Snapshots.Where(snapshot => snapshot.Created is not null && !bySource.ContainsKey(snapshot.FileId)))
        {
            added.Add(NewSnapshot(snapshot, bySource));
        }
        if (added.Count > 0)
        {
            // 足したときだけ並べ直す。何も足していないファイルの順を、保存で変えない。
            sources = sources.Concat(added).OrderBy(source => source.FileId).ToList();
        }

        var builder = new StringBuilder("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n");
        foreach (var source in sources)
        {
            var body = YamlNode.Map(false);
            body.Entries.AddRange(source.Body.Entries);
            if (source.ClassId == ControllerClassId)
            {
                SetReference(body, "m_StartSnapshot", data.StartSnapshot);
                SetReference(body, "m_TargetSnapshot", data.TargetSnapshot);
                SetReferences(
                    body, "m_Snapshots", data.Snapshots.Select(snapshot => snapshot.FileId).ToList(),
                    read.Snapshots.Select(snapshot => snapshot.FileId).ToList(), skipped);
                var exposed = YamlNode.Seq(false);
                exposed.Items.AddRange(
                    data.ExposedParameters.Select(parameter => Exposed(parameter, groups))
                        .Where(node => !removedGuids.Contains(node.GetText("guid") ?? string.Empty)));
                // 空のときは、Unity と同じ [] で書く。
                Set(body, "m_ExposedParameters", exposed.Items.Count > 0 ? exposed : YamlNode.Seq(true));
            }
            else if (source.ClassId == GroupClassId && groups.TryGetValue(source.FileId, out var group))
            {
                SetScalar(body, "m_Name", Text(group.Name));
                SetScalar(body, "m_Mute", Flag(group.IsMuted));
                SetScalar(body, "m_Solo", Flag(group.IsSolo));
                SetScalar(body, "m_BypassEffects", Flag(group.IsBypassed));
                SetReferences(body, "m_Children", Children(data, source.FileId), Children(read, source.FileId), skipped);
                // 足したグループのドキュメントは、Attenuation を 1 つだけ持つ。
                List<long> readEffects = readGroups.TryGetValue(source.FileId, out var readGroup)
                    ? readGroup.Effects.Select(effect => effect.FileId).ToList()
                    : group.Created is { } created ? [created.AttenuationFileId] : [];
                SetReferences(body, "m_Effects", group.Effects.Select(effect => effect.FileId).ToList(), readEffects, skipped);
            }
            else if (source.ClassId == EffectClassId)
            {
                if (effects.TryGetValue(source.FileId, out var effect))
                {
                    SetScalar(body, "m_Bypass", Flag(effect.IsBypassed));
                }
                KeepParameterBlocks(body);
            }
            else if (source.ClassId == SnapshotClassId && snapshots.TryGetValue(source.FileId, out var snapshot))
            {
                SetScalar(body, "m_Name", Text(snapshot.Name));
                SetVolumes(body, snapshot, data.Groups, removedGuids);
            }
            builder.Append(CultureInfo.InvariantCulture, $"--- !u!{source.ClassId} &{source.FileId}{(source.Stripped ? " stripped" : "")}\n");
            // Unity が書いたファイルは、空の値を引用符なしで持つ。触っていない行を、保存で変えない。
            YamlTree.EmitEntries(builder, [new(source.TopKey, body)], 0, keepBareEmpty: true);
        }
        return builder.ToString();
    }

    private static List<long> Children(AudioMixerData data, long parent)
    {
        return data.Groups.Where(group => group.Parent == parent).Select(group => group.FileId).ToList();
    }

    // 項目と順と既定値は、新しいファイルの Master と Attenuation と同じ。
    private static string NewGroupYaml(AudioMixerNewGroup created)
    {
        return string.Create(CultureInfo.InvariantCulture, $$"""
            --- !u!243 &{{created.FileId}}
            AudioMixerGroupController:
              m_ObjectHideFlags: 0
              m_CorrespondingSourceObject: {fileID: 0}
              m_PrefabInstance: {fileID: 0}
              m_PrefabAsset: {fileID: 0}
              m_Name: New Group
              m_AudioMixer: {fileID: {{ControllerFileId}}}
              m_GroupID: {{created.GroupGuid}}
              m_Children: []
              m_Volume: {{created.VolumeGuid}}
              m_Pitch: {{created.PitchGuid}}
              m_Send: 00000000000000000000000000000000
              m_Effects:
              - {fileID: {{created.AttenuationFileId}}}
              m_UserColorIndex: 0
              m_Mute: 0
              m_Solo: 0
              m_BypassEffects: 0
            --- !u!244 &{{created.AttenuationFileId}}
            AudioMixerEffectController:
              m_ObjectHideFlags: 3
              m_CorrespondingSourceObject: {fileID: 0}
              m_PrefabInstance: {fileID: 0}
              m_PrefabAsset: {fileID: 0}
              m_Name: ""
              m_EffectID: {{created.EffectGuid}}
              m_EffectName: Attenuation
              m_MixLevel: {{created.MixLevelGuid}}
              m_Parameters: []
              m_SendTarget: {fileID: 0}
              m_EnableWetMix: 0
              m_Bypass: 0

            """).ReplaceLineEndings("\n");
    }

    // 写しの元のドキュメントに重ねる。値に入らない鍵（ピッチ、加工）も、写しに入る。
    private static SceneYaml.Document NewSnapshot(AudioMixerSnapshotData snapshot, Dictionary<long, SceneYaml.Document> bySource)
    {
        var body = YamlNode.Map(false);
        if (snapshot.CopiedFrom is { } from && bySource.TryGetValue(from, out var source) && source.ClassId == SnapshotClassId)
        {
            body.Entries.AddRange(source.Body.Entries);
        }
        else
        {
            body.Entries.Add(new("m_ObjectHideFlags", YamlNode.Scalar("0")));
            body.Entries.Add(new("m_Name", YamlNode.Scalar(string.Empty)));
            body.Entries.Add(new("m_AudioMixer", Reference(ControllerFileId)));
            body.Entries.Add(new("m_SnapshotID", YamlNode.Scalar(string.Empty)));
            body.Entries.Add(new("m_FloatValues", YamlNode.Map(true)));
            body.Entries.Add(new("m_TransitionOverrides", YamlNode.Map(true)));
        }
        Set(body, "m_SnapshotID", YamlNode.Scalar(snapshot.Created!.SnapshotGuid));
        return new SceneYaml.Document(0, SnapshotClassId, snapshot.FileId, "AudioMixerSnapshotController", body);
    }

    private static void CollectGuids(HashSet<string> guids, YamlNode node)
    {
        if (node.Kind == YamlNodeKind.Scalar && node.Text.Length == GuidLength && node.Text.All(char.IsAsciiHexDigit)
            && node.Text.Any(c => c != '0'))
        {
            guids.Add(node.Text);
        }
        foreach (var child in node.Entries.Select(entry => entry.Value).Concat(node.Items))
        {
            CollectGuids(guids, child);
        }
    }

    private static YamlNode Exposed(AudioMixerExposedParameter parameter, Dictionary<long, AudioMixerGroupData> groups)
    {
        // 読んだ木をそのまま渡すと、値がスカラーだけの辞書は 1 行で書かれる。Unity と同じ複数行にするため、写す。
        var node = YamlNode.Map(false);
        if (parameter.Source is null)
        {
            var guid = parameter.Group is { } group && groups.TryGetValue(group, out var found)
                ? found.VolumeGuid
                : parameter.EffectParameterGuid ?? string.Empty;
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

    // Volumes と EffectValues にある鍵だけを書く。鍵の無いファイルが、往復で変わらないようにするため。
    private static void SetVolumes(
        YamlNode body, AudioMixerSnapshotData snapshot, IReadOnlyList<AudioMixerGroupData> groups, HashSet<string> removedGuids)
    {
        var values = YamlNode.Map(false);
        var old = body.Get("m_FloatValues")?.Entries ?? [];
        values.Entries.AddRange(old.Where(entry => !removedGuids.Contains(entry.Key)));
        var now = groups.Where(group => group.VolumeGuid.Length > 0 && snapshot.Volumes.ContainsKey(group.FileId))
            .Select(group => (Guid: group.VolumeGuid, Value: snapshot.Volumes[group.FileId]))
            .Concat(ShownParameters(groups).Where(parameter => snapshot.EffectValues.ContainsKey(parameter.Guid))
                .Select(parameter => (parameter.Guid, Value: snapshot.EffectValues[parameter.Guid])));
        foreach (var (guid, volume) in now)
        {
            // 同じ値は、読んだ書き方（-6.0 など）のまま残す。
            if (values.Get(guid) is { Kind: YamlNodeKind.Scalar } same
                && float.TryParse(same.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out var oldVolume) && oldVolume == volume)
            {
                continue;
            }
            Set(values, guid, YamlNode.Scalar(volume.ToString("R", CultureInfo.InvariantCulture)));
        }
        // 空のときは、読んだ {} のまま残す。中身があれば、Unity と同じ複数行で書く（読んだ木のままだと、1 行で書かれる）。
        if (values.Entries.Count > 0)
        {
            Set(body, "m_FloatValues", values);
        }
        else if (old.Count > 0)
        {
            Set(body, "m_FloatValues", YamlNode.Map(true));
        }
    }

    // 今の並びが読んだときと同じなら、読んだ形のまま残す。読むときに外した要素は、終わりに残す。
    private static void SetReferences(YamlNode map, string key, List<long> now, List<long> read, HashSet<long> skipped)
    {
        if (now.SequenceEqual(read))
        {
            return;
        }
        var known = read.ToHashSet();
        var rest = (map.Get(key)?.Items ?? [])
            .Where(item => !SceneYaml.TryFileId(item, out var id) || (!known.Contains(id) && !skipped.Contains(id)));
        var items = YamlNode.Seq(false);
        items.Items.AddRange(now.Select(Reference).Concat(rest));
        Set(map, key, items.Items.Count > 0 ? items : YamlNode.Seq(true));
    }

    private static void SetReference(YamlNode map, string key, long fileId)
    {
        if (map.Get(key) is { } old && SceneYaml.TryFileId(old, out var oldId) && oldId == fileId)
        {
            return;
        }
        Set(map, key, Reference(fileId));
    }

    private static YamlNode Reference(long fileId)
    {
        var node = YamlNode.Map(true);
        node.Entries.Add(new("fileID", YamlNode.Scalar(fileId.ToString(CultureInfo.InvariantCulture))));
        return node;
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

using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

public static partial class AudioMixerSerializer
{
    internal const int EffectClassId = 244;

    // m_Effects の順に読む。無い加工と、前に読んだ加工は外す（ランタイムと同じ）。知らない加工は、往復で残すために持つ。
    private static List<AudioMixerEffectData> ReadEffects(
        Dictionary<long, SceneYaml.Document> byId, SceneYaml.Document group, HashSet<long> read)
    {
        var effects = new List<AudioMixerEffectData>();
        foreach (var element in ReadItems(group.Body, "m_Effects", group.Line))
        {
            var id = ParseReference(element, "m_Effects", group.Line);
            if (Find(byId, id, EffectClassId) is not { } document || !read.Add(id))
            {
                continue;
            }
            var (line, body) = (document.Line, document.Body);
            var name = ReadText(body, "m_EffectName", line);
            var isBypassed = ReadBool(body, "m_Bypass", line);
            var guids = new Dictionary<string, string>();
            foreach (var parameter in ReadMaps(body, "m_Parameters", line))
            {
                var parameterName = ReadText(parameter, "m_ParameterName", line);
                // 知らない項目は使わない。同じ名前が 2 つあれば、初めのものを使う。
                if (AudioMixerEffectTypes.Find(name)?.Parameters.Any(info => info.Name == parameterName) == true
                    && !guids.ContainsKey(parameterName) && ReadText(parameter, "m_GUID", line) is { Length: > 0 } guid)
                {
                    guids[parameterName] = guid;
                }
            }
            effects.Add(new AudioMixerEffectData { FileId = id, TypeName = name, IsBypassed = isBypassed, ParameterGuids = guids });
        }
        return effects;
    }

    private static Dictionary<string, float> ReadEffectValues(YamlNode? values, List<AudioMixerGroupData> groups, int line)
    {
        var read = new Dictionary<string, float>();
        foreach (var (guid, _) in ShownParameters(groups))
        {
            if (values?.Get(guid) is null)
            {
                continue;
            }
            var value = SettingsAssetYaml.ReadFloat(values, guid, 0, line, Error);
            read[guid] = float.IsFinite(value) ? value : throw Error($"m_FloatValues の {guid} が有限の数でない", line);
        }
        return read;
    }

    /// <summary>知っている加工の、画面に出す項目のうち、ファイルに鍵があるもの。グループ、加工、項目の順。</summary>
    internal static IEnumerable<(string Guid, AudioMixerParameterInfo Info)> ShownParameters(IEnumerable<AudioMixerGroupData> groups)
    {
        foreach (var effect in groups.SelectMany(group => group.Effects))
        {
            foreach (var info in AudioMixerEffectTypes.Find(effect.TypeName)?.Parameters ?? [])
            {
                if (info.IsShown && effect.ParameterGuids.TryGetValue(info.Name, out var guid))
                {
                    yield return (guid, info);
                }
            }
        }
    }

    // 読んだ木をそのまま渡すと、値がスカラーだけの辞書は 1 行で書かれる。Unity と同じ複数行にするため、写す。
    private static void KeepParameterBlocks(YamlNode body)
    {
        if (body.Get("m_Parameters") is not { Kind: YamlNodeKind.Seq, Items.Count: > 0 } old || old.Items.Any(item => item.Kind != YamlNodeKind.Map))
        {
            return;
        }
        var parameters = YamlNode.Seq(false);
        foreach (var item in old.Items)
        {
            var copy = YamlNode.Map(false);
            copy.Entries.AddRange(item.Entries);
            parameters.Items.Add(copy);
        }
        Set(body, "m_Parameters", parameters);
    }

    // 項目の順は、新しいファイルの Attenuation と同じ。m_Parameters だけに中身が入る。
    private static string NewEffectYaml(AudioMixerNewEffect created)
    {
        var parameters = new StringBuilder();
        foreach (var info in AudioMixerEffectTypes.Find(created.TypeName)?.Parameters ?? [])
        {
            if (created.ParameterGuids.TryGetValue(info.Name, out var guid))
            {
                parameters.Append(CultureInfo.InvariantCulture, $"\n  - m_ParameterName: {info.Name}\n    m_GUID: {guid}");
            }
        }
        return string.Create(CultureInfo.InvariantCulture, $$"""
            --- !u!244 &{{created.FileId}}
            AudioMixerEffectController:
              m_ObjectHideFlags: 3
              m_CorrespondingSourceObject: {fileID: 0}
              m_PrefabInstance: {fileID: 0}
              m_PrefabAsset: {fileID: 0}
              m_Name: ""
              m_EffectID: {{created.EffectGuid}}
              m_EffectName: {{created.TypeName}}
              m_MixLevel: {{created.MixLevelGuid}}
              m_Parameters:{{(parameters.Length > 0 ? parameters.ToString() : " []")}}
              m_SendTarget: {fileID: 0}
              m_EnableWetMix: 0
              m_Bypass: 0

            """).ReplaceLineEndings("\n");
    }
}

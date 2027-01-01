using System.Globalization;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary><see cref="AnimatorControllerSerializer"/> の読む側。</summary>
internal sealed class AnimatorControllerReader
{
    private readonly Dictionary<long, SceneYaml.Document> _documents = [];
    private readonly AnimatorControllerSource _source;

    private AnimatorControllerReader(List<SceneYaml.Document> documents)
    {
        _source = new AnimatorControllerSource { Documents = documents };
        foreach (var document in documents)
        {
            if (!_documents.TryAdd(document.FileId, document))
            {
                throw new AnimatorControllerException($"fileID が重なっている: {document.FileId}", document.Line);
            }
        }
    }

    public static AnimatorControllerDocument Read(string yaml, string? path)
    {
        try
        {
            return new AnimatorControllerReader(SceneYaml.SplitDocuments(yaml)).ReadDocument(path);
        }
        catch (SceneYamlException exception)
        {
            // 行番号の付いた文なので、文に行を足さずに移す。
            throw new AnimatorControllerException(StripLine(exception), exception.Line);
        }
    }

    private static string StripLine(SceneYamlException exception)
    {
        var prefix = $"{exception.Line} 行目: ";
        return exception.Message.StartsWith(prefix, StringComparison.Ordinal) ? exception.Message[prefix.Length..] : exception.Message;
    }

    private AnimatorControllerDocument ReadDocument(string? path)
    {
        var controllers = _source.Documents.Where(document => document.ClassId == AnimatorControllerSerializer.ControllerClassId).ToList();
        if (controllers.Count != 1)
        {
            throw Error($"AnimatorController のドキュメントが 1 つでない（{controllers.Count}）", controllers.Count > 1 ? controllers[1].Line : 0);
        }
        var (line, body) = (controllers[0].Line, controllers[0].Body);
        var data = new AnimatorControllerData
        {
            Parameters = ReadMaps(body, "m_AnimatorParameters", line).Select(node => ReadParameter(node, line)).ToList(),
        };
        // 2 つ目以降のレイヤーは、木のまま書き戻すだけ。
        if (ReadMaps(body, "m_AnimatorLayers", line).FirstOrDefault() is not { } layer)
        {
            return new AnimatorControllerDocument(path, data, null, _source);
        }
        var stateMachineId = ReadReference(layer, "m_StateMachine", line);
        if (Find(stateMachineId, AnimatorControllerSerializer.StateMachineClassId) is not { } stateMachine)
        {
            throw Error($"m_StateMachine: fileID {stateMachineId} の AnimatorStateMachine が無い", line);
        }
        return new AnimatorControllerDocument(path, ReadStateMachine(data, stateMachine), stateMachineId, _source);
    }

    private AnimatorControllerData ReadStateMachine(AnimatorControllerData data, SceneYaml.Document document)
    {
        var (line, body) = (document.Line, document.Body);
        var states = new List<AnimatorStateData>();
        foreach (var element in ReadMaps(body, "m_ChildStates", line))
        {
            if (Find(ReadReference(element, "m_State", line), AnimatorControllerSerializer.StateClassId) is { } state)
            {
                states.Add(ReadState(state) with
                {
                    Position = ReadPosition(element, "m_Position", default, line),
                    ChildSource = element,
                });
            }
            else
            {
                AddDangling(document, "m_ChildStates", element);
            }
        }
        // 値は使わずに書き戻すが、形だけは確かめる。Runtime が読めないファイルを、開いて保存できてしまうため。
        ReadItems(body, "m_ChildStateMachines", line);
        return data with
        {
            States = states,
            BlendTrees = ReadBlendTrees(states),
            AnyStateTransitions = ReadTransitions(document, "m_AnyStateTransitions"),
            EntryTransitions = ReadReferences(document, "m_EntryTransitions", AnimatorControllerSerializer.EntryTransitionClassId)
                .Select(entry => new AnimatorEntryTransitionData(
                    entry.FileId, ReadReference(entry.Body, "m_DstState", entry.Line), ReadConditions(entry)))
                .ToList(),
            DefaultState = ReadReference(body, "m_DefaultState", line),
            AnyStatePosition = ReadPosition(body, "m_AnyStatePosition", data.AnyStatePosition, line),
            EntryPosition = ReadPosition(body, "m_EntryPosition", data.EntryPosition, line),
            ExitPosition = ReadPosition(body, "m_ExitPosition", data.ExitPosition, line),
        };
    }

    private AnimatorStateData ReadState(SceneYaml.Document document)
    {
        var (line, body) = (document.Line, document.Body);
        _source.Owned.Add(document.FileId);
        var speedParameter = ReadText(body, "m_SpeedParameter", line);
        return new AnimatorStateData
        {
            FileId = document.FileId,
            Name = ReadText(body, "m_Name", line),
            Motion = ReadMotion(body, line),
            Speed = ReadFloat(body, "m_Speed", 1, line),
            SpeedParameter = ReadBool(body, "m_SpeedParameterActive", false, line) ? speedParameter : null,
            Loop = ReadBool(body, "m_Loop", true, line),
            Transitions = ReadTransitions(document, "m_Transitions"),
        };
    }

    // 深い入れ子のファイルでスタックがあふれないように、再帰を使わない。自分を指す木もあるので、読んだ木を覚える。
    private List<BlendTreeData> ReadBlendTrees(List<AnimatorStateData> states)
    {
        var trees = new List<BlendTreeData>();
        var open = new Queue<AnimatorMotionReference?>(states.Select(state => state.Motion));
        HashSet<long> read = [];
        while (open.TryDequeue(out var motion))
        {
            if (motion is not { Guid.Length: 0 }
                || Find(motion.FileId, AnimatorControllerSerializer.BlendTreeClassId) is not { } document
                || !read.Add(document.FileId))
            {
                continue;
            }
            _source.Owned.Add(document.FileId);
            var tree = ReadBlendTree(document);
            trees.Add(tree);
            foreach (var child in tree.Children)
            {
                open.Enqueue(child.Motion);
            }
        }
        return trees;
    }

    private static BlendTreeData ReadBlendTree(SceneYaml.Document document)
    {
        var (line, body) = (document.Line, document.Body);
        return new BlendTreeData
        {
            FileId = document.FileId,
            Name = ReadText(body, "m_Name", line),
            Type = ReadEnum(body, "m_BlendType", BlendTreeType.Simple1D, line),
            ParameterX = ReadText(body, "m_BlendParameter", line),
            ParameterY = ReadText(body, "m_BlendParameterY", line),
            AutomaticThresholds = ReadBool(body, "m_UseAutomaticThresholds", true, line),
            MinThreshold = ReadFloat(body, "m_MinThreshold", 0, line),
            MaxThreshold = ReadFloat(body, "m_MaxThreshold", 1, line),
            Children = ReadMaps(body, "m_Childs", line)
                .Select(node => new BlendTreeChildData
                {
                    Motion = ReadMotion(node, line),
                    Threshold = ReadFloat(node, "m_Threshold", 0, line),
                    Position = ReadPosition(node, "m_Position", default, line),
                    Speed = ReadFloat(node, "m_TimeScale", 1, line),
                    Source = node,
                })
                .ToList(),
        };
    }

    private List<AnimatorTransitionData> ReadTransitions(SceneYaml.Document owner, string key)
    {
        return ReadReferences(owner, key, AnimatorControllerSerializer.StateTransitionClassId).Select(ReadTransition).ToList();
    }

    private static AnimatorTransitionData ReadTransition(SceneYaml.Document document)
    {
        var (line, body) = (document.Line, document.Body);
        var destination = ReadReference(body, "m_DstState", line);
        return new AnimatorTransitionData
        {
            FileId = document.FileId,
            Destination = ReadBool(body, "m_IsExit", false, line) ? null : destination,
            Conditions = ReadConditions(document),
            HasExitTime = ReadBool(body, "m_HasExitTime", true, line),
            ExitTime = ReadFloat(body, "m_ExitTime", 0.75f, line),
            HasFixedDuration = ReadBool(body, "m_HasFixedDuration", true, line),
            Duration = ReadFloat(body, "m_TransitionDuration", 0.25f, line),
            Offset = ReadFloat(body, "m_TransitionOffset", 0, line),
            InterruptionSource = ReadEnum(body, "m_InterruptionSource", TransitionInterruptionSource.None, line),
            OrderedInterruption = ReadBool(body, "m_OrderedInterruption", true, line),
            CanTransitionToSelf = ReadBool(body, "m_CanTransitionToSelf", true, line),
        };
    }

    private static List<AnimatorConditionData> ReadConditions(SceneYaml.Document document)
    {
        var line = document.Line;
        return ReadMaps(document.Body, "m_Conditions", line)
            .Select(node => new AnimatorConditionData(
                ReadText(node, "m_ConditionEvent", line),
                ReadEnum(node, "m_ConditionMode", AnimatorConditionMode.If, line),
                ReadFloat(node, "m_EventTreshold", 0, line))
            { Source = node })
            .ToList();
    }

    private static AnimatorParameterData ReadParameter(YamlNode node, int line)
    {
        return new AnimatorParameterData
        {
            Name = ReadText(node, "m_Name", line),
            Type = ReadEnum(node, "m_Type", AnimatorParameterType.Float, line),
            DefaultFloat = ReadFloat(node, "m_DefaultFloat", 0, line),
            DefaultInt = ReadInt(node, "m_DefaultInt", 0, line),
            DefaultBool = ReadBool(node, "m_DefaultBool", false, line),
            Source = node,
        };
    }

    private static AnimatorMotionReference? ReadMotion(YamlNode map, int line)
    {
        var fileId = ReadReference(map, "m_Motion", line);
        if (map.Get("m_Motion") is not { Kind: YamlNodeKind.Map } node)
        {
            return null;
        }
        var guid = ReadText(node, "guid", line);
        var type = ReadInt(node, "type", 0, line);
        if (guid.Length == 0)
        {
            return fileId == 0 ? null : new AnimatorMotionReference(fileId, guid, 0);
        }
        return AssetGuid.TryParse(guid, out _)
            ? new AnimatorMotionReference(fileId, guid, type)
            : throw Error($"m_Motion の guid が GUID の形でない: {guid}", line);
    }

    // 並びの要素が指すドキュメント。無いドキュメントを指す要素は、書き戻すために控える。
    private List<SceneYaml.Document> ReadReferences(SceneYaml.Document owner, string key, int classId)
    {
        var found = new List<SceneYaml.Document>();
        foreach (var element in ReadItems(owner.Body, key, owner.Line))
        {
            if (Find(ParseReference(element, key, owner.Line), classId) is { } document)
            {
                _source.Owned.Add(document.FileId);
                found.Add(document);
            }
            else
            {
                AddDangling(owner, key, element);
            }
        }
        return found;
    }

    private void AddDangling(SceneYaml.Document owner, string key, YamlNode element)
    {
        if (!_source.Dangling.TryGetValue((owner.FileId, key), out var elements))
        {
            _source.Dangling.Add((owner.FileId, key), elements = []);
        }
        elements.Add(element);
    }

    private SceneYaml.Document? Find(long fileId, int classId)
    {
        return fileId != 0 && _documents.TryGetValue(fileId, out var document) && document.ClassId == classId ? document : null;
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

    private static GraphPosition ReadPosition(YamlNode map, string key, GraphPosition fallback, int line)
    {
        return map.Get(key) switch
        {
            null or { Kind: YamlNodeKind.Scalar, Text.Length: 0 } => fallback,
            { Kind: YamlNodeKind.Map } node => new(ReadFloat(node, "x", fallback.X, line), ReadFloat(node, "y", fallback.Y, line)),
            _ => throw Error($"{key} が辞書でない", line),
        };
    }

    private static string ReadText(YamlNode map, string key, int line)
    {
        return SettingsAssetYaml.ReadText(map, key, line, Error) ?? string.Empty;
    }

    private static float ReadFloat(YamlNode map, string key, float fallback, int line)
    {
        return SettingsAssetYaml.ReadFloat(map, key, fallback, line, Error);
    }

    private static int ReadInt(YamlNode map, string key, int fallback, int line)
    {
        if (SettingsAssetYaml.ReadText(map, key, line, Error) is not { } text)
        {
            return fallback;
        }
        return !text.StartsWith('+') && int.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var value)
            ? value
            : throw Error($"{key} が整数でない: {text}", line);
    }

    private static bool ReadBool(YamlNode map, string key, bool fallback, int line)
    {
        return ReadInt(map, key, fallback ? 1 : 0, line) != 0;
    }

    private static T ReadEnum<T>(YamlNode map, string key, T fallback, int line)
        where T : struct, Enum
    {
        var value = ReadInt(map, key, Convert.ToInt32(fallback, CultureInfo.InvariantCulture), line);
        var result = (T)Enum.ToObject(typeof(T), value);
        return Enum.IsDefined(result) ? result : throw Error($"{key} が知らない番号: {value}", line);
    }

    private static Exception Error(string message, int line)
    {
        return new AnimatorControllerException(message, line);
    }
}

using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// <see cref="AnimatorControllerSerializer"/> の書く側。読んだ木の写しを作り、知っている項目だけを差し替える。
/// 元の木は変えない（Undo の前の値も、同じ木を指すため）。
/// </summary>
internal sealed class AnimatorControllerWriter
{
    // 新しく作るときの中身。Unity が書くものと同じ項目を、同じ順に並べる。
    private const string ObjectFrame = """
        m_ObjectHideFlags: 1
        m_CorrespondingSourceObject: {fileID: 0}
        m_PrefabInstance: {fileID: 0}
        m_PrefabAsset: {fileID: 0}

        """;

    private static readonly YamlNode s_newController = YamlTree.Parse("""
        m_ObjectHideFlags: 0
        m_CorrespondingSourceObject: {fileID: 0}
        m_PrefabInstance: {fileID: 0}
        m_PrefabAsset: {fileID: 0}
        m_Name:
        serializedVersion: 6
        m_AnimatorParameters: []
        m_AnimatorLayers: []
        m_EvaluateTransitionsOnStart: 1
        """);

    private static readonly YamlNode s_newLayer = YamlTree.Parse("""
        serializedVersion: 5
        m_Name: Base Layer
        m_StateMachine: {fileID: 0}
        m_Mask: {fileID: 0}
        m_Motions: []
        m_Behaviours: []
        m_BlendingMode: 0
        m_SyncedLayerIndex: -1
        m_DefaultWeight: 0
        m_IKPass: 0
        m_SyncedLayerAffectsTiming: 0
        m_Controller: {fileID: 9100000}
        """);

    private static readonly YamlNode s_newParameter = YamlTree.Parse("""
        m_Name:
        m_Type: 1
        m_DefaultFloat: 0
        m_DefaultInt: 0
        m_DefaultBool: 0
        m_Controller: {fileID: 9100000}
        """);

    private static readonly YamlNode s_newStateMachine = YamlTree.Parse("serializedVersion: 7\n" + ObjectFrame + """
        m_Name: Base Layer
        m_ChildStates: []
        m_ChildStateMachines: []
        m_AnyStateTransitions: []
        m_EntryTransitions: []
        m_StateMachineTransitions: {}
        m_StateMachineBehaviours: []
        m_AnyStatePosition: {x: 50, y: 20, z: 0}
        m_EntryPosition: {x: 50, y: 120, z: 0}
        m_ExitPosition: {x: 800, y: 120, z: 0}
        m_ParentStateMachinePosition: {x: 800, y: 20, z: 0}
        m_DefaultState: {fileID: 0}
        """);

    private static readonly YamlNode s_newChildState = YamlTree.Parse("""
        serializedVersion: 1
        m_State: {fileID: 0}
        m_Position: {x: 0, y: 0, z: 0}
        """);

    private static readonly YamlNode s_newState = YamlTree.Parse("serializedVersion: 6\n" + ObjectFrame + """
        m_Name:
        m_Speed: 1
        m_Loop: 1
        m_CycleOffset: 0
        m_Transitions: []
        m_StateMachineBehaviours: []
        m_Position: {x: 50, y: 50, z: 0}
        m_IKOnFeet: 0
        m_WriteDefaultValues: 1
        m_Mirror: 0
        m_SpeedParameterActive: 0
        m_MirrorParameterActive: 0
        m_CycleOffsetParameterActive: 0
        m_TimeParameterActive: 0
        m_Motion: {fileID: 0}
        m_Tag:
        m_SpeedParameter:
        m_MirrorParameter:
        m_CycleOffsetParameter:
        m_TimeParameter:
        """);

    private static readonly YamlNode s_newTransition = YamlTree.Parse(ObjectFrame + """
        m_Name:
        m_Conditions: []
        m_DstStateMachine: {fileID: 0}
        m_DstState: {fileID: 0}
        m_Solo: 0
        m_Mute: 0
        m_IsExit: 0
        serializedVersion: 3
        m_TransitionDuration: 0.25
        m_TransitionOffset: 0
        m_ExitTime: 0.75
        m_HasExitTime: 1
        m_HasFixedDuration: 1
        m_InterruptionSource: 0
        m_OrderedInterruption: 1
        m_CanTransitionToSelf: 1
        """);

    private static readonly YamlNode s_newEntryTransition = YamlTree.Parse(ObjectFrame + """
        m_Name:
        m_Conditions: []
        m_DstStateMachine: {fileID: 0}
        m_DstState: {fileID: 0}
        m_Solo: 0
        m_Mute: 0
        m_IsExit: 0
        serializedVersion: 1
        """);

    private static readonly YamlNode s_newBlendTree = YamlTree.Parse(ObjectFrame + """
        m_Name:
        m_Childs: []
        m_BlendParameter:
        m_BlendParameterY:
        m_MinThreshold: 0
        m_MaxThreshold: 1
        m_UseAutomaticThresholds: 1
        m_NormalizedBlendValues: 0
        m_BlendType: 0
        """);

    private static readonly YamlNode s_newBlendTreeChild = YamlTree.Parse("""
        serializedVersion: 2
        m_Motion: {fileID: 0}
        m_Threshold: 0
        m_Position: {x: 0, y: 0}
        m_TimeScale: 1
        m_CycleOffset: 0
        m_DirectBlendParameter:
        m_Mirror: 0
        """);

    private readonly AnimatorControllerDocument _document;
    private readonly AnimatorControllerSource _source;
    private readonly Dictionary<long, SceneYaml.Document> _read;
    private readonly SortedDictionary<long, SceneYaml.Document> _output = [];

    private AnimatorControllerWriter(AnimatorControllerDocument document)
    {
        _document = document;
        _source = document.Source;
        _read = _source.Documents.ToDictionary(item => item.FileId);
    }

    public static string Write(AnimatorControllerDocument document)
    {
        return new AnimatorControllerWriter(document).Write();
    }

    private string Write()
    {
        foreach (var document in _source.Documents.Where(document => !_source.Owned.Contains(document.FileId)))
        {
            _output[document.FileId] = document;
        }
        var data = _document.Data;
        PutController(data);
        PutStateMachine(data);
        foreach (var state in data.States)
        {
            PutState(state);
        }
        foreach (var transition in data.States.SelectMany(state => state.Transitions).Concat(data.AnyStateTransitions))
        {
            PutTransition(transition);
        }
        foreach (var transition in data.EntryTransitions)
        {
            var body = Put(transition.FileId, AnimatorControllerSerializer.EntryTransitionClassId, "AnimatorTransition", s_newEntryTransition);
            Set(body, "m_Conditions", Conditions(transition.Conditions));
            Set(body, "m_DstState", Reference(transition.Destination));
        }
        foreach (var tree in data.BlendTrees)
        {
            PutBlendTree(tree);
        }

        var builder = new StringBuilder("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n");
        foreach (var document in _output.Values)
        {
            builder.Append(CultureInfo.InvariantCulture, $"--- !u!{document.ClassId} &{document.FileId}{(document.Stripped ? " stripped" : "")}\n");
            var body = Copy(document.Body);
            // 2 つ目からのレイヤーの遷移は、読んだドキュメントのまま書く。条件を 1 行にして、触っていない行を変えないようにする。
            if (body.Get("m_Conditions") is { Kind: YamlNodeKind.Seq } conditions)
            {
                Set(body, "m_Conditions", Sequence(conditions.Items.Select(item => item.Kind == YamlNodeKind.Map ? Copy(item) : item)));
            }
            YamlTree.EmitEntries(builder, [new(document.TopKey, body)], 0);
        }
        return builder.ToString();
    }

    private void PutController(AnimatorControllerData data)
    {
        var fileId = _source.Documents.Find(document => document.ClassId == AnimatorControllerSerializer.ControllerClassId)?.FileId
            ?? AnimatorControllerSerializer.ControllerFileId;
        var body = Put(fileId, AnimatorControllerSerializer.ControllerClassId, "AnimatorController", s_newController);
        // 名前の編集はファイルを動かすだけなので、書くたびにファイル名に合わせる。
        Set(body, "m_Name", Text(_document.Name));
        Set(body, "m_AnimatorParameters", Sequence(data.Parameters.Select(Parameter)));
        if (body.Get("m_AnimatorLayers") is not { Kind: YamlNodeKind.Seq, Items.Count: > 0 })
        {
            var layer = Copy(s_newLayer);
            Set(layer, "m_StateMachine", Reference(_document.StateMachineFileId));
            Set(layer, "m_Controller", Reference(fileId));
            Set(body, "m_AnimatorLayers", Sequence([layer]));
        }
    }

    private void PutStateMachine(AnimatorControllerData data)
    {
        var fileId = _document.StateMachineFileId;
        var body = Put(fileId, AnimatorControllerSerializer.StateMachineClassId, "AnimatorStateMachine", s_newStateMachine);
        Set(body, "m_ChildStates", Sequence(data.States.Select(ChildState), fileId, "m_ChildStates"));
        Set(body, "m_AnyStateTransitions",
            Sequence(data.AnyStateTransitions.Select(transition => Reference(transition.FileId)), fileId, "m_AnyStateTransitions"));
        Set(body, "m_EntryTransitions",
            Sequence(data.EntryTransitions.Select(transition => Reference(transition.FileId)), fileId, "m_EntryTransitions"));
        SetPosition(body, "m_AnyStatePosition", data.AnyStatePosition);
        SetPosition(body, "m_EntryPosition", data.EntryPosition);
        SetPosition(body, "m_ExitPosition", data.ExitPosition);
        Set(body, "m_DefaultState", Reference(data.DefaultState));
    }

    private void PutState(AnimatorStateData state)
    {
        var body = Put(state.FileId, AnimatorControllerSerializer.StateClassId, "AnimatorState", s_newState);
        Set(body, "m_Name", Text(state.Name));
        Set(body, "m_Speed", Number(state.Speed));
        Set(body, "m_Loop", Flag(state.Loop), after: "m_Speed");
        Set(body, "m_Transitions",
            Sequence(state.Transitions.Select(transition => Reference(transition.FileId)), state.FileId, "m_Transitions"));
        Set(body, "m_SpeedParameterActive", Flag(state.SpeedParameter is not null));
        Set(body, "m_Motion", Motion(state.Motion));
        // 「なし」のときは、Unity が残した名前を消さない。
        if (state.SpeedParameter is { } parameter)
        {
            Set(body, "m_SpeedParameter", Text(parameter));
        }
    }

    private void PutTransition(AnimatorTransitionData transition)
    {
        var body = Put(transition.FileId, AnimatorControllerSerializer.StateTransitionClassId, "AnimatorStateTransition", s_newTransition);
        Set(body, "m_Conditions", Conditions(transition.Conditions));
        Set(body, "m_DstState", Reference(transition.Destination ?? 0));
        Set(body, "m_IsExit", Flag(transition.Destination is null));
        Set(body, "m_TransitionDuration", Number(transition.Duration));
        Set(body, "m_TransitionOffset", Number(transition.Offset));
        Set(body, "m_ExitTime", Number(transition.ExitTime));
        Set(body, "m_HasExitTime", Flag(transition.HasExitTime));
        Set(body, "m_HasFixedDuration", Flag(transition.HasFixedDuration));
        Set(body, "m_InterruptionSource", Number((int)transition.InterruptionSource));
        Set(body, "m_OrderedInterruption", Flag(transition.OrderedInterruption));
        Set(body, "m_CanTransitionToSelf", Flag(transition.CanTransitionToSelf));
    }

    private void PutBlendTree(BlendTreeData tree)
    {
        var body = Put(tree.FileId, AnimatorControllerSerializer.BlendTreeClassId, "BlendTree", s_newBlendTree);
        Set(body, "m_Name", Text(tree.Name));
        Set(body, "m_Childs", Sequence(tree.Children.Select(child => BlendTreeChild(tree, child))));
        Set(body, "m_BlendParameter", Text(tree.ParameterX));
        Set(body, "m_BlendParameterY", Text(tree.ParameterY));
        Set(body, "m_MinThreshold", Number(tree.MinThreshold));
        Set(body, "m_MaxThreshold", Number(tree.MaxThreshold));
        Set(body, "m_UseAutomaticThresholds", Flag(tree.AutomaticThresholds));
        Set(body, "m_BlendType", Number((int)tree.Type));
    }

    private static YamlNode BlendTreeChild(BlendTreeData tree, BlendTreeChildData child)
    {
        var node = Copy(child.Source ?? s_newBlendTreeChild);
        Set(node, "m_Motion", Motion(child.Motion));
        Set(node, "m_Threshold", Number(child.Threshold));
        SetPosition(node, "m_Position", child.Position);
        Set(node, "m_TimeScale", Number(child.Speed));
        if (child.Source is null)
        {
            // 動きには使わない。Unity で Direct に変えたときに、無い名前にならないように入れる。
            Set(node, "m_DirectBlendParameter", Text(tree.ParameterX));
        }
        return node;
    }

    /// <summary>書くドキュメントに入れて、差し替えてよい本文の写しを返す。</summary>
    private YamlNode Put(long fileId, int classId, string topKey, YamlNode template)
    {
        var read = _read.GetValueOrDefault(fileId);
        var body = Copy(read?.Body ?? template);
        _output[fileId] = read is null ? new SceneYaml.Document(0, classId, fileId, topKey, body) : read with { Body = body };
        return body;
    }

    private static YamlNode Parameter(AnimatorParameterData parameter)
    {
        var node = Copy(parameter.Source ?? s_newParameter);
        Set(node, "m_Name", Text(parameter.Name));
        Set(node, "m_Type", Number((int)parameter.Type));
        Set(node, "m_DefaultFloat", Number(parameter.DefaultFloat));
        Set(node, "m_DefaultInt", Number(parameter.DefaultInt));
        Set(node, "m_DefaultBool", Flag(parameter.DefaultBool));
        return node;
    }

    private static YamlNode ChildState(AnimatorStateData state)
    {
        var node = Copy(state.ChildSource ?? s_newChildState);
        Set(node, "m_State", Reference(state.FileId));
        SetPosition(node, "m_Position", state.Position);
        return node;
    }

    private static YamlNode Conditions(IEnumerable<AnimatorConditionData> conditions)
    {
        return Sequence(conditions.Select(condition =>
        {
            var node = condition.Source is null ? YamlNode.Map(false) : Copy(condition.Source);
            Set(node, "m_ConditionMode", Number((int)condition.Mode));
            Set(node, "m_ConditionEvent", Text(condition.Parameter));
            Set(node, "m_EventTreshold", Number(condition.Threshold));
            return node;
        }));
    }

    private static YamlNode Motion(AnimatorMotionReference? motion)
    {
        var node = Reference(motion?.FileId ?? 0);
        if (motion is { Guid.Length: > 0 })
        {
            Set(node, "guid", YamlNode.Scalar(motion.Guid));
            Set(node, "type", Number(motion.Type));
        }
        return node;
    }

    // 読んだときに無いドキュメントを指していた要素は、並びの終わりに戻す。
    private YamlNode Sequence(IEnumerable<YamlNode> items, long owner, string key)
    {
        return Sequence(items.Concat(_source.Dangling.GetValueOrDefault((owner, key)) ?? []));
    }

    private static YamlNode Sequence(IEnumerable<YamlNode> items)
    {
        var node = YamlNode.Seq(false);
        node.Items.AddRange(items);
        return node;
    }

    // 値がスカラーだけの辞書も、複数行で書く。
    private static YamlNode Copy(YamlNode source)
    {
        var node = YamlNode.Map(false);
        node.Entries.AddRange(source.Entries);
        return node;
    }

    private static void Set(YamlNode map, string key, YamlNode value, string? after = null)
    {
        var index = map.Entries.FindIndex(entry => entry.Key == key);
        if (index >= 0)
        {
            map.Entries[index] = new(key, value);
            return;
        }
        var previous = after is null ? -1 : map.Entries.FindIndex(entry => entry.Key == after);
        map.Entries.Insert(previous < 0 ? map.Entries.Count : previous + 1, new(key, value));
    }

    // x と y だけを差し替える。z は残す。
    private static void SetPosition(YamlNode map, string key, GraphPosition position)
    {
        var node = YamlNode.Map(true);
        node.Entries.AddRange(map.Get(key)?.Entries ?? []);
        Set(node, "x", Number(position.X));
        Set(node, "y", Number(position.Y));
        Set(map, key, node);
    }

    private static YamlNode Reference(long fileId)
    {
        var node = YamlNode.Map(true);
        node.Entries.Add(new("fileID", YamlNode.Scalar(fileId.ToString(CultureInfo.InvariantCulture))));
        return node;
    }

    // 引用符が無いと、- は並びの印に、Null は空の値に読まれる。
    private static YamlNode Text(string text)
    {
        return YamlNode.Scalar(text, quoted: text.StartsWith('-') || text.Equals("null", StringComparison.OrdinalIgnoreCase));
    }

    private static YamlNode Number(float value)
    {
        return YamlNode.Scalar(value.ToString("R", CultureInfo.InvariantCulture));
    }

    private static YamlNode Number(int value)
    {
        return YamlNode.Scalar(value.ToString(CultureInfo.InvariantCulture));
    }

    private static YamlNode Flag(bool value)
    {
        return Number(value ? 1 : 0);
    }
}

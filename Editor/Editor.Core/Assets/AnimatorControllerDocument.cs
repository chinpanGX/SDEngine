using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>読んだファイルの中身のうち、書き戻すために持つもの。新しく作った文書では空。</summary>
internal sealed class AnimatorControllerSource
{
    public List<SceneYaml.Document> Documents { get; init; } = [];

    /// <summary>値（<see cref="AnimatorControllerData"/>）に読んだ状態、遷移、Blend Tree の fileID。値から消えたら、ドキュメントを書かない。</summary>
    public HashSet<long> Owned { get; } = [];

    /// <summary>無いドキュメントを指す、並びの要素。鍵は、並びを持つドキュメントの fileID と、並びの項目の名前。</summary>
    public Dictionary<(long Owner, string Key), List<YamlNode>> Dangling { get; } = [];
}

/// <summary>メモリ上の Animator Controller（<c>.controller</c>）。</summary>
public sealed class AnimatorControllerDocument : SettingsAssetDocument<AnimatorControllerData>
{
    /// <param name="stateMachineFileId">Base Layer の AnimatorStateMachine の fileID。null なら、新しく作る。</param>
    public AnimatorControllerDocument(string? path = null, AnimatorControllerData? data = null, long? stateMachineFileId = null)
        : this(path, data ?? new AnimatorControllerData(), stateMachineFileId, new AnimatorControllerSource())
    {
    }

    internal AnimatorControllerDocument(
        string? path, AnimatorControllerData data, long? stateMachineFileId, AnimatorControllerSource source)
        : base(path, data)
    {
        Source = source;
        StateMachineFileId = stateMachineFileId ?? NewFileId();
    }

    public AnimatorControllerData Data => Value;

    internal long StateMachineFileId { get; private set; }

    internal AnimatorControllerSource Source { get; private set; }

    private protected override string Label => "Animator Controller";

    /// <summary>新しい状態、遷移、Blend Tree の番号。文書の中の番号（中身の無い参照の番号も）と重ならない。</summary>
    public long NewFileId()
    {
        var used = UsedFileIds();
        long id;
        do
        {
            id = Random.Shared.NextInt64(long.MinValue, long.MaxValue);
        }
        while (used.Contains(id));
        return id;
    }

    /// <summary>
    /// 読み直したファイルの中身に、全部を入れ替える。値だけを替えると、外で足した知らない項目が、次の保存で消える。
    /// </summary>
    internal void Load(AnimatorControllerData data, AnimatorControllerSource source, long stateMachineFileId, int revisionDelta)
    {
        Source = source;
        StateMachineFileId = stateMachineFileId;
        Apply(data, revisionDelta);
    }

    private protected override string Write()
    {
        return AnimatorControllerSerializer.Write(this);
    }

    private HashSet<long> UsedFileIds()
    {
        HashSet<long> used = [0, AnimatorControllerSerializer.ControllerFileId, StateMachineFileId, Data.DefaultState];
        foreach (var document in Source.Documents)
        {
            used.Add(document.FileId);
            AddReferences(used, document.Body);
        }
        foreach (var state in Data.States)
        {
            used.Add(state.FileId);
            used.Add(state.Motion?.FileId ?? 0);
        }
        foreach (var transition in Data.States.SelectMany(state => state.Transitions).Concat(Data.AnyStateTransitions))
        {
            used.Add(transition.FileId);
            used.Add(transition.Destination ?? 0);
        }
        foreach (var transition in Data.EntryTransitions)
        {
            used.Add(transition.FileId);
            used.Add(transition.Destination);
        }
        foreach (var tree in Data.BlendTrees)
        {
            used.Add(tree.FileId);
            used.UnionWith(tree.Children.Select(child => child.Motion?.FileId ?? 0));
        }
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

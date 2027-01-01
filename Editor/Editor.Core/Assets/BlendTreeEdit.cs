using System.Globalization;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Animator Controller の中の Blend Tree の編集。どの関数も、渡した値を変えずに、新しい値を返す。
/// tree は木の番号、index は子の 0 からの番号。断るときは、どれも <see cref="AnimatorControllerEditException"/> を投げる。
/// 値を見るのは、変わった項目だけ（<see cref="AnimatorControllerEdit"/> と同じ）。
/// </summary>
public static class BlendTreeEdit
{
    // 0 だと、子の 1 周の長さが無限になる。
    private const float SmallestSpeed = 0.01f;

    public static BlendTreeData Find(AnimatorControllerData data, long tree)
    {
        return data.BlendTrees.FirstOrDefault(other => other.FileId == tree)
            ?? throw new AnimatorControllerEditException($"Blend Tree が無い: {tree}");
    }

    /// <summary>状態の Motion を、新しい木に替える。Float のパラメータが無ければ、Blend を足す。</summary>
    public static AnimatorControllerData Create(AnimatorControllerData data, long state, long newTree)
    {
        var parameter = data.Parameters.FirstOrDefault(other => other.Type == AnimatorParameterType.Float)?.Name;
        if (parameter is null)
        {
            parameter = AnimatorControllerEdit.MakeUniqueName("Blend", data.Parameters.Select(other => other.Name));
            data = AnimatorControllerEdit.AddParameter(data, new AnimatorParameterData { Name = parameter });
        }
        var tree = new BlendTreeData { FileId = newTree, Name = "Blend Tree", ParameterX = parameter, ParameterY = parameter };
        return AnimatorControllerEdit.SetState(
            data with { BlendTrees = [.. data.BlendTrees, tree] }, state, before => before with { Motion = Local(newTree) });
    }

    /// <param name="change">名前、種類、2 つのパラメータだけを変えてよい。渡された値の <c>with</c> で書く。</param>
    public static AnimatorControllerData SetTree(AnimatorControllerData data, long tree, Func<BlendTreeData, BlendTreeData> change)
    {
        var before = Find(data, tree);
        var after = change(before);
        AnimatorControllerEdit.RequireUnchanged(
            after == before with { Name = after.Name, Type = after.Type, ParameterX = after.ParameterX, ParameterY = after.ParameterY },
            "名前、種類、パラメータのほか");
        AnimatorControllerEdit.Require(before.Name == after.Name || after.Name.Length > 0, "Blend Tree の名前が空");
        if (before.Type != after.Type)
        {
            AnimatorControllerEdit.Require(after.Type != BlendTreeType.Direct, "Direct は使えない");
            AnimatorControllerEdit.Require(Enum.IsDefined(after.Type), $"Blend Tree の種類が無い: {(int)after.Type}");
        }
        RequireParameter(data, before.ParameterX, after.ParameterX);
        RequireParameter(data, before.ParameterY, after.ParameterY);
        return WithTree(data, after);
    }

    /// <summary>オンにすると、今の一番小さい値と大きい値のあいだに割り当てる。</summary>
    public static AnimatorControllerData SetAutomaticThresholds(AnimatorControllerData data, long tree, bool value)
    {
        var before = Find(data, tree);
        if (before.AutomaticThresholds == value)
        {
            return data;
        }
        AnimatorControllerEdit.Require(before.Type == BlendTreeType.Simple1D, "Automate Thresholds は、1D だけで使える");
        AnimatorControllerEdit.Require(before.Children.Count >= 2,
            $"Automate Thresholds は、子が 2 つ以上で使える（Blend Tree の子は {before.Children.Count} 個）");
        return WithChildren(data, WithRange(before, before.Children) with { AutomaticThresholds = value }, before.Children);
    }

    /// <summary>最後に足す。</summary>
    /// <param name="motion">null なら、空の子。</param>
    public static AnimatorControllerData AddChild(AnimatorControllerData data, long tree, AnimatorMotionReference? motion)
    {
        var before = Find(data, tree);
        var children = before.Children;
        var threshold = children.Count switch
        {
            0 => 0,
            1 => 1,
            _ => children[^1].Threshold + (children[^1].Threshold - children[^2].Threshold),
        };
        RequireThreshold(threshold);
        return WithChildren(data, before, [.. children, new BlendTreeChildData { Motion = motion, Threshold = threshold }]);
    }

    /// <summary>最後に、同じパラメータを使う空の木を足す。</summary>
    public static AnimatorControllerData AddBlendTree(AnimatorControllerData data, long tree, long newTree)
    {
        var parent = Find(data, tree);
        var added = new BlendTreeData { FileId = newTree, Name = "BlendTree", ParameterX = parent.ParameterX, ParameterY = parent.ParameterY };
        return AddChild(data with { BlendTrees = [.. data.BlendTrees, added] }, tree, Local(newTree));
    }

    public static AnimatorControllerData RemoveChild(AnimatorControllerData data, long tree, int index)
    {
        var before = Find(data, tree);
        RequireChild(before, index);
        return Prune(WithChildren(data, before, AnimatorControllerEdit.RemoveAt(before.Children, index)));
    }

    /// <summary>
    /// <paramref name="from"/> の子を抜いて、<paramref name="to"/> に入れる。1D では、しきい値だけを元の場所に残す。
    /// </summary>
    public static AnimatorControllerData MoveChild(AnimatorControllerData data, long tree, int from, int to)
    {
        var before = Find(data, tree);
        RequireChild(before, from);
        RequireChild(before, to);
        var moved = AnimatorControllerEdit.Move(before.Children, from, to);
        if (before.Type == BlendTreeType.Simple1D)
        {
            moved = [.. moved.Select((child, i) => child with { Threshold = before.Children[i].Threshold })];
        }
        return WithChildren(data, before, moved);
    }

    /// <param name="change">Motion、位置、Speed だけを変えてよい。渡された値の <c>with</c> で書く。Speed の 0 は、小さい数に直す。</param>
    public static AnimatorControllerData SetChild(
        AnimatorControllerData data, long tree, int index, Func<BlendTreeChildData, BlendTreeChildData> change)
    {
        var parent = Find(data, tree);
        RequireChild(parent, index);
        var before = parent.Children[index];
        var after = change(before);
        AnimatorControllerEdit.RequireUnchanged(before.Threshold.Equals(after.Threshold), nameof(after.Threshold));
        AnimatorControllerEdit.RequireUnchanged(ReferenceEquals(before.Source, after.Source), nameof(after.Source));
        if (before.Position != after.Position)
        {
            AnimatorControllerEdit.RequirePosition(after.Position);
        }
        if (!before.Speed.Equals(after.Speed))
        {
            AnimatorControllerEdit.Require(float.IsFinite(after.Speed), "Speed が有限の数でない");
            after = after with { Speed = after.Speed == 0 ? SmallestSpeed : after.Speed };
        }
        var changed = WithTree(data, parent with { Children = AnimatorControllerEdit.ReplaceAt(parent.Children, index, after) });
        return before.Motion == after.Motion ? changed : Prune(changed);
    }

    /// <summary>しきい値を変えて、小さい順に並べ直す。同じ値の順は変えない。</summary>
    /// <returns>新しい値と、並べ直したあとの、その子の番号。</returns>
    public static (AnimatorControllerData Data, int Index) SetThreshold(AnimatorControllerData data, long tree, int index, float value)
    {
        var before = Find(data, tree);
        RequireChild(before, index);
        AnimatorControllerEdit.Require(!before.AutomaticThresholds, "Automate Thresholds がオンのあいだは、しきい値を変えられない");
        RequireThreshold(value);
        var order = before.Children
            .Select((child, i) => (Child: i == index ? child with { Threshold = value } : child, Index: i))
            .OrderBy(item => item.Child.Threshold)
            .ToList();
        return (WithChildren(data, before, [.. order.Select(item => item.Child)]), order.FindIndex(item => item.Index == index));
    }

    /// <summary>状態からたどれない木を除く。除くものが無ければ、渡した値をそのまま返す。</summary>
    internal static AnimatorControllerData Prune(AnimatorControllerData data)
    {
        if (data.BlendTrees.Count == 0)
        {
            return data;
        }
        var trees = data.BlendTrees.ToDictionary(tree => tree.FileId);
        HashSet<long> reached = [];
        var open = new Queue<AnimatorMotionReference?>(data.States.Select(state => state.Motion));
        while (open.TryDequeue(out var motion))
        {
            if (motion is { Guid.Length: 0 } && trees.TryGetValue(motion.FileId, out var tree) && reached.Add(tree.FileId))
            {
                foreach (var child in tree.Children)
                {
                    open.Enqueue(child.Motion);
                }
            }
        }
        return reached.Count == trees.Count ? data : data with { BlendTrees = [.. data.BlendTrees.Where(tree => reached.Contains(tree.FileId))] };
    }

    /// <summary>その Motion が指す木。クリップ、空、無い木を指すものでは null。</summary>
    public static BlendTreeData? TreeOf(AnimatorControllerData data, AnimatorMotionReference? motion)
    {
        return motion is { Guid.Length: 0 } ? data.BlendTrees.FirstOrDefault(tree => tree.FileId == motion.FileId) : null;
    }

    /// <summary>
    /// 木の中をたどってよい子（親の木の番号と、子の番号）。<paramref name="root"/> が指す木からたどる。
    /// 同じ木を指す子が 2 つ以上あるときは、ランタイムの読み込みが使う子と同じ、根に近い最初の 1 つだけを入れる。
    /// これに無い子の中をたどると、輪や、枝が倍々に増えるファイルで終わらなくなる。
    /// </summary>
    public static IReadOnlySet<(long Tree, int Child)> OpenChildren(AnimatorControllerData data, AnimatorMotionReference? root)
    {
        HashSet<(long Tree, int Child)> children = [];
        if (TreeOf(data, root) is not { } first)
        {
            return children;
        }
        HashSet<long> used = [first.FileId];
        var open = new Queue<BlendTreeData>([first]);
        while (open.TryDequeue(out var tree))
        {
            for (var i = 0; i < tree.Children.Count; i++)
            {
                if (TreeOf(data, tree.Children[i].Motion) is { } child && used.Add(child.FileId))
                {
                    children.Add((tree.FileId, i));
                    open.Enqueue(child);
                }
            }
        }
        return children;
    }

    private static AnimatorMotionReference Local(long fileId)
    {
        return new AnimatorMotionReference(fileId, string.Empty, 0);
    }

    private static AnimatorControllerData WithTree(AnimatorControllerData data, BlendTreeData tree)
    {
        return data with { BlendTrees = [.. data.BlendTrees.Select(other => other.FileId == tree.FileId ? tree : other)] };
    }

    // 子の数か順を変えたあとは、オンならしきい値を割り当て直し、オフなら最小と最大を子に合わせる。
    private static AnimatorControllerData WithChildren(AnimatorControllerData data, BlendTreeData tree, IReadOnlyList<BlendTreeChildData> children)
    {
        return WithTree(data, tree.AutomaticThresholds ? tree with { Children = Spread(tree, children) } : WithRange(tree, children));
    }

    private static BlendTreeData WithRange(BlendTreeData tree, IReadOnlyList<BlendTreeChildData> children)
    {
        return children.Count == 0
            ? tree with { Children = children }
            : tree with
            {
                Children = children,
                MinThreshold = children.Min(child => child.Threshold),
                MaxThreshold = children.Max(child => child.Threshold),
            };
    }

    private static List<BlendTreeChildData> Spread(BlendTreeData tree, IReadOnlyList<BlendTreeChildData> children)
    {
        var last = children.Count - 1;
        return [.. children.Select((child, i) => child with { Threshold = At(i) })];

        float At(int i)
        {
            // 最後は、丸めの差を出さないように、最大そのものにする。
            return i == 0 ? tree.MinThreshold
                : i == last ? tree.MaxThreshold
                : (float)(tree.MinThreshold + (((double)tree.MaxThreshold - tree.MinThreshold) * i / last));
        }
    }

    private static void RequireChild(BlendTreeData tree, int index)
    {
        AnimatorControllerEdit.Require(index >= 0 && index < tree.Children.Count,
            string.Create(CultureInfo.InvariantCulture, $"子の番号が無い: {index}（Blend Tree の子は {tree.Children.Count} 個）"));
    }

    private static void RequireThreshold(float value)
    {
        AnimatorControllerEdit.Require(float.IsFinite(value), "しきい値が有限の数でない");
    }

    private static void RequireParameter(AnimatorControllerData data, string before, string after)
    {
        if (before == after)
        {
            return;
        }
        var parameter = data.Parameters.FirstOrDefault(other => other.Name == after);
        AnimatorControllerEdit.Require(parameter is not null, $"Blend Tree のパラメータが無い: {after}");
        AnimatorControllerEdit.Require(parameter!.Type == AnimatorParameterType.Float, $"Blend Tree のパラメータが Float でない: {after}");
    }
}

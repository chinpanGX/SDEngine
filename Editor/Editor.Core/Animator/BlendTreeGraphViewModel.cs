using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Animator;

namespace SDEngine.Editor.Core.Animator;

/// <summary>木の図の箱。<paramref name="X"/> と <paramref name="Y"/> は左上。</summary>
/// <param name="Tree">木の箱ではその木、クリップと空の箱では親の木。</param>
/// <param name="Parent">親の木。外の木では 0。</param>
/// <param name="Child">親の木の中の番号。外の木では -1。</param>
public sealed record BlendTreeNode(long Tree, long Parent, int Child, bool IsTree, string Name, double X, double Y)
{
    /// <summary>外の木は消せない。</summary>
    public bool CanDelete => Child >= 0;
}

/// <summary>親の箱の右の辺から、子の箱の左の辺までの線。</summary>
public sealed record BlendTreeLine(GraphPosition From, GraphPosition To);

/// <summary>
/// 状態 1 つの Blend Tree の図。作るのは <see cref="AnimatorWindowViewModel"/> だけ。編集と、ほかの選択との入れ替えは、窓が行う。
/// </summary>
public sealed class BlendTreeGraphViewModel : ObservableObject
{
    public const double NodeWidth = 200;
    public const double NodeHeight = 40;

    private const double ColumnWidth = 260;
    private const double RowHeight = 60;

    private readonly AnimatorWindowViewModel _window;
    private string _stateName = string.Empty;

    internal BlendTreeGraphViewModel(AnimatorWindowViewModel window)
    {
        _window = window;
    }

    public bool IsOpen { get; private set; }

    /// <summary>開いている状態の番号。</summary>
    public long State { get; private set; }

    public string StateName
    {
        get => _stateName;
        private set => SetProperty(ref _stateName, value);
    }

    /// <summary>親、子の順に、深さ優先で並べる。</summary>
    public IReadOnlyList<BlendTreeNode> Nodes { get; private set; } = [];

    public IReadOnlyList<BlendTreeLine> Lines { get; private set; } = [];

    public BlendTreeNode? SelectedNode
    {
        get => Selected;
        set => _window.SelectTreeNode(value);
    }

    internal BlendTreeNode? Selected { get; private set; }

    /// <summary>選んだ木に、空の子を足す。クリップの箱なら、その親の木に足す。</summary>
    public void AddMotion()
    {
        _window.AddToSelectedTree(nested: false);
    }

    public void AddBlendTree()
    {
        _window.AddToSelectedTree(nested: true);
    }

    /// <summary>外の木では、何もしない。</summary>
    public void DeleteSelected()
    {
        _window.DeleteSelectedTreeNode();
    }

    /// <summary>外の木を選んで開く。</summary>
    internal void Open(AnimatorControllerData data, AnimatorStateData state, BlendTreeData root, AssetReferenceCatalog? assets)
    {
        State = state.FileId;
        StateName = state.Name;
        var (nodes, lines) = Build(data, root, assets);
        Show(nodes, lines, nodes[0]);
        IsOpen = true;
        OnPropertyChanged(nameof(IsOpen));
    }

    internal void Close()
    {
        if (!IsOpen)
        {
            return;
        }
        IsOpen = false;
        Show([], [], null);
        OnPropertyChanged(nameof(IsOpen));
    }

    /// <summary>文書が変わったあとの値に合わせる。木が無くなっていたら閉じる。</summary>
    internal void Read(AnimatorControllerData data, AssetReferenceCatalog? assets)
    {
        if (!IsOpen)
        {
            return;
        }
        var state = data.States.FirstOrDefault(other => other.FileId == State);
        if (BlendTreeEdit.TreeOf(data, state?.Motion) is not { } root)
        {
            Close();
            return;
        }
        StateName = state!.Name;
        var (nodes, lines) = Build(data, root, assets);
        if (!nodes.SequenceEqual(Nodes))
        {
            Show(nodes, lines, Selected is { } selected ? FindAgain(nodes, selected) : null);
        }
    }

    internal void Select(BlendTreeNode? node)
    {
        if (node != Selected)
        {
            Selected = node;
            OnPropertyChanged(nameof(SelectedNode));
        }
    }

    // 箱と選択を、両方とも入れてから知らせる。片方ずつだと、画面が、もう無い箱を選ぼうとする。
    private void Show(IReadOnlyList<BlendTreeNode> nodes, IReadOnlyList<BlendTreeLine> lines, BlendTreeNode? selected)
    {
        (Nodes, Lines, Selected) = (nodes, lines, selected);
        OnPropertyChanged(nameof(Lines));
        OnPropertyChanged(nameof(Nodes));
        OnPropertyChanged(nameof(SelectedNode));
    }

    private static BlendTreeNode FindAgain(List<BlendTreeNode> nodes, BlendTreeNode old)
    {
        var same = old.IsTree
            ? nodes.Where(node => node.IsTree && node.Parent == old.Parent && node.Tree == old.Tree).OrderByDescending(node => node.Child == old.Child)
            : nodes.Where(node => !node.IsTree && node.Parent == old.Parent && node.Child == old.Child);
        return same.FirstOrDefault() ?? nodes.FirstOrDefault(node => node.IsTree && node.Tree == old.Parent) ?? nodes[0];
    }

    // 深い入れ子でスタックがあふれないように、再帰を使わない。
    private static (List<BlendTreeNode> Nodes, List<BlendTreeLine> Lines) Build(
        AnimatorControllerData data, BlendTreeData root, AssetReferenceCatalog? assets)
    {
        var nodes = new List<BlendTreeNode>();
        // nodes と同じ並びの、親の箱の添字。外の木は -1。
        var parents = new List<int>();
        var open = new Stack<(AnimatorMotionReference? Motion, int Parent, int Child, int Depth)>();
        open.Push((new AnimatorMotionReference(root.FileId, string.Empty, 0), -1, -1, 0));
        var rows = 0;
        while (open.TryPop(out var item))
        {
            var tree = BlendTreeEdit.TreeOf(data, item.Motion);
            // 自分を指す木のファイルでも止まるように、根からの道に出た木の中は、もう 1 度たどらない。
            IReadOnlyList<BlendTreeChildData> children = tree is null || IsOnPath(tree.FileId, item.Parent) ? [] : tree.Children;
            var index = nodes.Count;
            var parent = item.Parent < 0 ? 0 : nodes[item.Parent].Tree;
            nodes.Add(new BlendTreeNode(
                tree?.FileId ?? parent, parent, item.Child, tree is not null, AnimatorGraphInspectorViewModel.MotionNameOf(data, assets, item.Motion),
                item.Depth * ColumnWidth, children.Count == 0 ? rows++ * RowHeight : 0));
            parents.Add(item.Parent);
            for (var i = children.Count - 1; i >= 0; i--)
            {
                open.Push((children[i].Motion, index, i, item.Depth + 1));
            }
        }

        // 子は親より後ろにあるので、後ろから見ると、子の y が先に決まる。
        var last = new double?[nodes.Count];
        for (var i = nodes.Count - 1; i > 0; i--)
        {
            var parent = parents[i];
            last[parent] ??= nodes[i].Y;
            nodes[parent] = nodes[parent] with { Y = (nodes[i].Y + last[parent]!.Value) / 2 };
        }
        var lines = nodes.Skip(1).Select((node, i) =>
        {
            var parent = nodes[parents[i + 1]];
            return new BlendTreeLine(
                new GraphPosition((float)(parent.X + NodeWidth), (float)(parent.Y + (NodeHeight / 2))),
                new GraphPosition((float)node.X, (float)(node.Y + (NodeHeight / 2))));
        });
        return (nodes, lines.ToList());

        bool IsOnPath(long tree, int parent)
        {
            for (; parent >= 0; parent = parents[parent])
            {
                if (nodes[parent].Tree == tree)
                {
                    return true;
                }
            }
            return false;
        }
    }
}

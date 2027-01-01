using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Animator;

namespace SDEngine.Editor.Core.Animator;

// 木の図の出入りと、木の箱、木の Inspector、ほかの選択をつなぐ部分。
public sealed partial class AnimatorWindowViewModel
{
    private BlendTreeGraphViewModel? _blendTree;
    private BlendTreeInspectorViewModel? _treeInspector;
    private bool _isSelectingChild;

    public BlendTreeGraphViewModel BlendTree => _blendTree ??= new BlendTreeGraphViewModel(this);

    /// <summary>状態の木の図を開いて、外の木を選ぶ。状態の Motion が木でなければ、何もしない。</summary>
    public void OpenBlendTree(long state)
    {
        if (_document?.Data is not { } data
            || data.States.FirstOrDefault(other => other.FileId == state) is not { } found
            || BlendTreeEdit.TreeOf(data, found.Motion) is not { } tree)
        {
            return;
        }
        EndTransition();
        BlendTree.Open(data, found, tree, _assets);
        SelectTreeNode(BlendTree.SelectedNode);
    }

    /// <summary>状態の図に戻って、その状態の箱を選ぶ。</summary>
    public void CloseBlendTree()
    {
        if (!BlendTree.IsOpen)
        {
            return;
        }
        var state = BlendTree.State;
        BlendTree.Close();
        Select(null, StartNode(TransitionOwner.State(state)), null);
    }

    /// <summary>選んだ状態の Motion を、新しい木に替えて、図を開く。再生中でも、パラメータが要れば足す。</summary>
    public void CreateBlendTreeInSelected()
    {
        if (_document is null || _selectedNode is not { Kind: AnimatorNodeKind.State, FileId: var state })
        {
            return;
        }
        var newTree = _document.NewFileId();
        if (Edit("Create Blend Tree", data => BlendTreeEdit.Create(data, state, newTree)))
        {
            OpenBlendTree(state);
        }
    }

    internal void SelectTreeNode(BlendTreeNode? node)
    {
        if (node is null)
        {
            BlendTree.Select(null);
            UpdateInspector();
            return;
        }
        SetProperty(ref _selectedParameter, null, nameof(SelectedParameter));
        SetProperty(ref _selectedNode, null, nameof(SelectedNode));
        SetProperty(ref _selectedEdge, null, nameof(SelectedEdge));
        BlendTree.Select(node);
        UpdateInspector();
        if (_treeInspector is { } inspector)
        {
            _isSelectingChild = true;
            inspector.SelectedChild = node.IsTree ? null : inspector.Children.ElementAtOrDefault(node.Child);
            _isSelectingChild = false;
        }
    }

    internal void AddToSelectedTree(bool nested)
    {
        if (_document is null || BlendTree.SelectedNode is not { Tree: var tree })
        {
            return;
        }
        if (nested)
        {
            var newTree = _document.NewFileId();
            Edit("Add Blend Tree", data => BlendTreeEdit.AddBlendTree(data, tree, newTree));
        }
        else
        {
            Edit("Add Motion", data => BlendTreeEdit.AddChild(data, tree, null));
        }
    }

    internal void DeleteSelectedTreeNode()
    {
        if (BlendTree.SelectedNode is { Child: >= 0 } node
            && Edit("Remove Motion", data => BlendTreeEdit.RemoveChild(data, node.Parent, node.Child)))
        {
            // 次の子が同じ番号に来ても、選ばない。続けて押した Delete で、選んでいない子が消えるため。
            SelectTreeNode(TreeBox(node.Parent));
        }
    }

    // 表で選んだ子がクリップなら、その箱を選ぶ。木の箱は選ばない。Inspector がその木に替わり、親の側のしきい値を続けて直せないため。
    private void OnTreeChildSelected(long tree, int? child)
    {
        if (_isSelectingChild || BlendTree.SelectedNode is not { } selected)
        {
            return;
        }
        // 同じ木の箱が 2 つ以上あるファイルでは、選んでいる箱を残す。最初の箱に移ると、続けて押した Delete で、選んでいない子が消えるため。
        BlendTree.Select(
            BlendTree.Nodes.FirstOrDefault(node => !node.IsTree && node.Parent == tree && node.Child == child)
            ?? (selected.IsTree && selected.Tree == tree ? selected : TreeBox(tree)));
    }

    private BlendTreeNode? TreeBox(long tree)
    {
        return BlendTree.Nodes.FirstOrDefault(node => node.IsTree && node.Tree == tree);
    }

    // 木が無くなって閉じたときは、木の箱を選んでいたときだけ、状態の箱を選ぶ。選んでいるエンティティを外さないため。
    private void SyncBlendTree(AnimatorControllerData data)
    {
        var wasSelected = BlendTree.SelectedNode is not null;
        BlendTree.Read(data, _assets);
        if (wasSelected && !BlendTree.IsOpen)
        {
            Select(null, StartNode(TransitionOwner.State(BlendTree.State)), null);
        }
    }
}

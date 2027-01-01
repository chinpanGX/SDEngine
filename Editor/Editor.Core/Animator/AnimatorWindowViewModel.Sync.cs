using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Animator;

// 文書の値を、箱、行、矢印に読み直す部分。
public sealed partial class AnimatorWindowViewModel
{
    /// <summary>
    /// 今ある箱と行の実体を使い続け、値だけを読み直す。作り直すと、フォーカスのある部品が消え、次のキーが窓に届くため。
    /// 値を写すだけで、編集は積まない。
    /// </summary>
    private void Sync()
    {
        var data = _document?.Data;
        if (data is null)
        {
            Nodes.Clear();
            Parameters.Clear();
            Edges = [];
            Select(null, null, null);
            ApplyLive();
            return;
        }
        SyncNodes(data);
        SyncParameters(data);
        Edges = AnimatorGraphGeometry.CreateEdges(data);

        if (_selectedNode is { } node && !Nodes.Contains(node))
        {
            SetProperty(ref _selectedNode, null, nameof(SelectedNode));
        }
        if (_selectedParameter is { } parameter && !Parameters.Contains(parameter))
        {
            SetProperty(ref _selectedParameter, null, nameof(SelectedParameter));
        }
        if (_selectedEdge is { } edge)
        {
            // 矢印は毎回作り直すので、持ち主と番号で探し直す。
            SetProperty(
                ref _selectedEdge, Edges.FirstOrDefault(other => other.Owner == edge.Owner && other.FileId == edge.FileId), nameof(SelectedEdge));
        }
        // 元の状態が無くなったら、無い番号で遷移を作らないように、途中をやめる。
        if (_transitionOwner is { } owner && StartNode(owner) is null)
        {
            EndTransition();
        }
        SyncBlendTree(data);
        ApplyLive();
    }

    // 並びは、状態（ファイルの順）、Entry、Any State、Exit。状態の箱は番号で、ほかの 3 つは種類で対応させる。
    private void SyncNodes(AnimatorControllerData data)
    {
        // 無くなった状態の箱を先に消す。後から消すと、残る箱が前へ Move され、ListBox がその箱を入れ直してフォーカスが外れるため。
        for (var i = Nodes.Count - 1; i >= 0; i--)
        {
            var node = Nodes[i];
            if (node.Kind == AnimatorNodeKind.State && data.States.All(state => state.FileId != node.FileId))
            {
                Nodes.RemoveAt(i);
            }
        }
        for (var i = 0; i < data.States.Count; i++)
        {
            var state = data.States[i];
            // i より前は、もう対応させた箱。同じ状態が 2 回あるファイルも読めるので、1 つの箱を 2 回使わないように、残りから探す。
            var node = Place(
                Nodes.Skip(i).FirstOrDefault(other => other.Kind == AnimatorNodeKind.State && other.FileId == state.FileId), i, state.FileId);
            node.Read(state.Name, state.Position, state.FileId == data.DefaultState);
        }
        // 同じ状態が 2 回から 1 回に減ったときは、対応しなかった箱が、対応させた箱の後ろに残る。
        while (Nodes.Count > data.States.Count && Nodes[data.States.Count].Kind == AnimatorNodeKind.State)
        {
            Nodes.RemoveAt(data.States.Count);
        }
        ReadFixed(AnimatorNodeKind.Entry, "Entry", data.EntryPosition, data.States.Count);
        ReadFixed(AnimatorNodeKind.AnyState, "Any State", data.AnyStatePosition, data.States.Count + 1);
        ReadFixed(AnimatorNodeKind.Exit, "Exit", data.ExitPosition, data.States.Count + 2);

        void ReadFixed(AnimatorNodeKind kind, string name, GraphPosition position, int index)
        {
            var node = Nodes.FirstOrDefault(other => other.Kind == kind);
            if (node is null)
            {
                node = new AnimatorNodeViewModel(this, kind, 0);
                Nodes.Insert(index, node);
            }
            node.Read(name, position, false);
        }

        AnimatorNodeViewModel Place(AnimatorNodeViewModel? node, int index, long fileId)
        {
            if (node is null)
            {
                node = new AnimatorNodeViewModel(this, AnimatorNodeKind.State, fileId);
                Nodes.Insert(index, node);
            }
            else if (Nodes.IndexOf(node) != index)
            {
                Nodes.Move(Nodes.IndexOf(node), index);
            }
            return node;
        }
    }

    // 並びは、ファイルの順。名前が同じ行を使い続ける。名前の変更（と、その Undo）では、同じ位置の行を使い続ける。
    private void SyncParameters(AnimatorControllerData data)
    {
        var oldNames = Parameters.Select(row => row.Name).ToList();
        var newNames = data.Parameters.Select(parameter => parameter.Name).ToList();
        var oldRows = Parameters.ToList();
        List<AnimatorParameterRowViewModel> rows = [];
        for (var i = 0; i < data.Parameters.Count; i++)
        {
            var parameter = data.Parameters[i];
            // 同じ名前のパラメータが 2 つあるファイルも読めるので、1 つの行を 2 回使わないように、まだ使っていない行から探す。
            var row = oldRows.FirstOrDefault(other => other.Name == parameter.Name && !rows.Contains(other));
            if (row is null && oldRows.Count == newNames.Count && !newNames.Contains(oldNames[i]) && !oldNames.Contains(parameter.Name))
            {
                row = oldRows[i];
            }
            rows.Add(row ?? new AnimatorParameterRowViewModel(this));
        }
        for (var i = Parameters.Count - 1; i >= 0; i--)
        {
            if (!rows.Contains(Parameters[i]))
            {
                Parameters.RemoveAt(i);
            }
        }
        for (var i = 0; i < rows.Count; i++)
        {
            var index = Parameters.IndexOf(rows[i]);
            if (index < 0)
            {
                Parameters.Insert(i, rows[i]);
            }
            else if (index != i)
            {
                Parameters.Move(index, i);
            }
            rows[i].Read(data.Parameters[i]);
        }
    }
}

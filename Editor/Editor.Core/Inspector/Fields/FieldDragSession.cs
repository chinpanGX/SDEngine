using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// スライダーのドラッグ 1 回分。途中の値（<see cref="Update"/>）はデータに反映するが、Undo には積まない。
/// <see cref="Commit"/> で「開始の値 → 最後の値」の 1 項目を積む（<see cref="UndoTransaction"/>）。
/// <see cref="Cancel"/> は開始の値に戻す。履歴につながっていない行（型情報だけで作った ViewModel）は、履歴を使わず値だけを書き換える。
/// 書き込み先は、シーンのコンポーネント（<c>SetFieldsCommand</c>）か、<see cref="IFieldEditSink"/> が作るコマンド（Volume Profile）。
/// </summary>
internal sealed class FieldDragSession
{
    private readonly FieldViewModel _field;
    private readonly Func<JsonNode?, IUndoableCommand>? _makeCommand;
    private readonly UndoTransaction? _transaction;
    private readonly JsonNode? _startValue;
    private readonly bool _inert;
    private readonly IDisposable? _hold;
    private bool _closed;
    private bool _abandoned;

    public FieldDragSession(FieldViewModel field, ComponentEditContext? context, string typeName)
        : this(
            field,
            context?.Undo,
            context is null
                ? null
                : value => SetFieldsCommand.Create(context.Scene, context.Entity, typeName, (field.ValuePath, value)),
            field.IsStored)
    {
    }

    /// <param name="undo">履歴。無いときは、履歴を使わず値だけを書き換える。</param>
    /// <param name="makeCommand">値から、書き込むコマンドを作る。<paramref name="undo"/> があるときは要る。</param>
    /// <param name="storedInData">書き込み先にこのフィールドの値があるか。無いときは書き込まない（Undo にも Changed にも載らないため）。</param>
    /// <param name="hold">ドラッグが終わったら閉じるもの。値を書き終えたあとに閉じる。</param>
    public FieldDragSession(
        FieldViewModel field, UndoStack? undo, Func<JsonNode?, IUndoableCommand>? makeCommand, bool storedInData, IDisposable? hold = null)
    {
        _hold = hold;
        _field = field;
        _makeCommand = makeCommand;
        _startValue = field.Value?.DeepClone();
        // 履歴につながっているのにデータに値が無い行は、書き込まない（Undo にも Changed にも載らないため）。
        _inert = !field.Owner.CanEdit(field);
        if (undo is not null && storedInData)
        {
            _transaction = undo.BeginTransaction("Set " + field.Name);
        }
    }

    /// <summary>
    /// 欄が捨てられるときに呼ぶ。まだ終わっていなければ、ここまでの値で確定する。開いたままだと、同じ履歴のほかの編集が全部できなくなるため。
    /// このあとに届く <see cref="Update"/>、<see cref="Commit"/>、<see cref="Cancel"/> は、何もしない。
    /// </summary>
    public void Abandon()
    {
        try
        {
            if (!_closed)
            {
                Commit();
            }
        }
        finally
        {
            _abandoned = true;
        }
    }

    public void Update(JsonNode? value)
    {
        if (_abandoned)
        {
            return;
        }
        ThrowIfClosed();
        if (_inert)
        {
            return;
        }
        if (_transaction is null)
        {
            _field.SetValue(value);
            return;
        }
        _transaction.Apply(_makeCommand!(value));
    }

    public void Commit()
    {
        if (_abandoned)
        {
            return;
        }
        ThrowIfClosed();
        _closed = true;
        try
        {
            _transaction?.Commit();
        }
        finally
        {
            _hold?.Dispose();
        }
    }

    public void Cancel()
    {
        if (_abandoned)
        {
            return;
        }
        ThrowIfClosed();
        _closed = true;
        try
        {
            if (_inert)
            {
                return;
            }
            if (_transaction is null)
            {
                _field.SetValue(_startValue);
                return;
            }
            _transaction.Cancel();
        }
        finally
        {
            _hold?.Dispose();
        }
    }

    private void ThrowIfClosed()
    {
        if (_closed)
        {
            throw new InvalidOperationException("ドラッグはすでに終わっている");
        }
    }
}

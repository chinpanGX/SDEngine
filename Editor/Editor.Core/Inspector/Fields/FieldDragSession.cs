using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// スライダーのドラッグ 1 回分。途中の値（<see cref="Update"/>）はデータに反映するが、Undo には積まない。
/// <see cref="Commit"/> で「開始の値 → 最後の値」の 1 項目を積む（D-EDT-10。FR-EDT-08 の <see cref="UndoTransaction"/>）。
/// <see cref="Cancel"/> は開始の値に戻す。履歴につながっていない行（型情報だけで作った ViewModel）は、履歴を使わず値だけを書き換える。
/// </summary>
internal sealed class FieldDragSession
{
    private readonly FieldViewModel _field;
    private readonly ComponentEditContext? _context;
    private readonly string _typeName;
    private readonly UndoTransaction? _transaction;
    private readonly JsonNode? _startValue;
    private readonly bool _inert;
    private bool _closed;

    public FieldDragSession(FieldViewModel field, ComponentEditContext? context, string typeName)
    {
        _field = field;
        _context = context;
        _typeName = typeName;
        _startValue = field.Value?.DeepClone();
        // 履歴につながっているのにデータに値が無い行は、書き込まない（Undo にも Changed にも載らないため）。
        _inert = !field.Owner.CanEdit(field);
        if (context is not null && field.IsStored)
        {
            _transaction = context.Undo.BeginTransaction("Set " + field.Name);
        }
    }

    public void Update(JsonNode? value)
    {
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
        _transaction.Apply(MakeCommand(value));
    }

    public void Commit()
    {
        ThrowIfClosed();
        _closed = true;
        _transaction?.Commit();
    }

    public void Cancel()
    {
        ThrowIfClosed();
        _closed = true;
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

    private SetFieldsCommand MakeCommand(JsonNode? value)
    {
        return SetFieldsCommand.Create(_context!.Scene, _context.Entity, _typeName, (_field.ValuePath, value));
    }

    private void ThrowIfClosed()
    {
        if (_closed)
        {
            throw new InvalidOperationException("ドラッグはすでに終わっている");
        }
    }
}

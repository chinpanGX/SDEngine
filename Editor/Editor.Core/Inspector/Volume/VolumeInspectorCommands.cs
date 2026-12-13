using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Volume の Inspector の Undo のコマンド。パラメータの変更、override の切替、Add Override、Remove は
/// <see cref="VolumeProfileCommands"/>（Volume Profile の保存と読み込み）。ここには、Inspector が複数をまとめて 1 回の Undo にするもの
/// （Reset、ALL / NONE）と、Profile の割り当て（New / Clone）を置く。どれも、メモリ上の Profile だけを変える（ファイルへは保存の操作）。
/// </summary>
public static class VolumeInspectorCommands
{
    /// <summary>ALL / NONE。オーバーライドの全パラメータの override のチェックを、まとめて入れる / 外す（Undo 1 回）。値は変えない。</summary>
    public static IUndoableCommand SetAllOverrides(
        VolumeProfileDocument document, ComponentSchema schema, bool overrideState)
    {
        var component = document.Find(schema.TypeName) ?? throw new KeyNotFoundException($"持っていないオーバーライド: {schema.TypeName}");
        var commands = schema.Fields
            .Where(field => component.Parameters.ContainsKey(field.Name))
            .Select(field => VolumeProfileCommands.SetOverride(document, schema.TypeName, field.Name, overrideState));
        return new CompositeCommand($"{(overrideState ? "ALL" : "NONE")} {schema.TypeName}", commands);
    }

    /// <summary>⋮ の Reset。全パラメータを型情報の既定値（override も既定）にして、有効チェックも入れる（Undo 1 回）。</summary>
    public static IUndoableCommand Reset(VolumeProfileDocument document, ComponentSchema schema)
    {
        var component = document.Find(schema.TypeName) ?? throw new KeyNotFoundException($"持っていないオーバーライド: {schema.TypeName}");
        var commands = new List<IUndoableCommand>();
        foreach (var field in schema.Fields.Where(field => component.Parameters.ContainsKey(field.Name)))
        {
            var defaults = VolumeProfileDocument.DefaultParameter(document.Schema, field);
            commands.Add(VolumeProfileCommands.Set(document, schema.TypeName, field.Name, defaults.OverrideState, defaults.Value));
        }
        if (!component.Active)
        {
            commands.Add(VolumeProfileCommands.SetActive(document, schema.TypeName, true));
        }
        return new CompositeCommand($"Reset {schema.TypeName}", commands);
    }

    /// <summary>
    /// [New] / [Clone]。Profile を作って置き場に足し、Volume の <c>profile</c> のパスをそれに替える（Undo 1 回）。
    /// Undo で、パスを元に戻し、作った Profile を置き場と未保存の一覧から外す（Redo で、同じ Profile を戻す）。
    /// </summary>
    /// <param name="source">Clone の元。New は null。</param>
    public static IUndoableCommand AssignNewProfile(
        ComponentEditContext context, VolumeProfileStore store, string path, VolumeProfileDocument? source)
    {
        return new AssignNewProfileCommand(context, store, VolumeProfileStore.Normalize(path), source);
    }

    [EditorCommand("Volume.AssignNewProfile")]
    private sealed class AssignNewProfileCommand : IUndoableCommand
    {
        private readonly ComponentEditContext _context;
        private readonly VolumeProfileStore _store;
        private readonly string _path;
        private readonly VolumeProfileDocument? _source;
        private VolumeProfileDocument? _document;
        private SetFieldsCommand? _assign;

        public AssignNewProfileCommand(
            ComponentEditContext context, VolumeProfileStore store, string path, VolumeProfileDocument? source)
        {
            _context = context;
            _store = store;
            _path = path;
            _source = source;
        }

        public string Name => (_source is null ? "New " : "Clone ") + "Volume Profile";

        public void Do()
        {
            _document ??= _source is null ? _store.CreateEmpty(_path) : _store.CreateClone(_source, _path);
            _store.Add(_path, _document);
            _assign = SetFieldsCommand.Create(
                _context.Scene, _context.Entity, VolumeEditorViewModel.TypeName,
                (VolumeEditorViewModel.ProfileField, JsonValue.Create(_store.ReferenceFor(_path))));
            try
            {
                _assign.Do();
            }
            catch
            {
                _store.Remove(_path, _document);
                throw;
            }
        }

        public void Undo()
        {
            _assign!.Undo();
            _store.Remove(_path, _document!);
        }
    }
}

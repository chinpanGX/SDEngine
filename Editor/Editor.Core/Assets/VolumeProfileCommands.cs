using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Volume Profile の編集の Undo のコマンド。Inspector が <c>UndoStack.Execute</c> に渡す。
/// どれも、<see cref="VolumeProfileDocument"/> のメモリ上の内容だけを変える（ファイルへは Save のとき）。
/// </summary>
public static class VolumeProfileCommands
{
    /// <summary>パラメータの値を変える。override は変えない。</summary>
    public static IUndoableCommand SetValue(VolumeProfileDocument document, string typeName, string field, JsonNode? value)
    {
        return new SetParameterCommand(document, typeName, field, null, true, value?.DeepClone());
    }

    /// <summary>パラメータの override のチェックを変える。値は変えない。</summary>
    public static IUndoableCommand SetOverride(VolumeProfileDocument document, string typeName, string field, bool overrideState)
    {
        return new SetParameterCommand(document, typeName, field, overrideState, false, null);
    }

    /// <summary>override と値を同時に変える（値を編集したら override も入れる、など）。</summary>
    public static IUndoableCommand Set(
        VolumeProfileDocument document, string typeName, string field, bool overrideState, JsonNode? value)
    {
        return new SetParameterCommand(document, typeName, field, overrideState, true, value?.DeepClone());
    }

    /// <summary>コンポーネントの有効チェックを変える（<c>m_Active</c>）。</summary>
    public static IUndoableCommand SetActive(VolumeProfileDocument document, string typeName, bool active)
    {
        return new SetActiveCommand(document, typeName, active);
    }

    /// <summary>Add Override。型情報の既定値で足す。</summary>
    public static IUndoableCommand AddComponent(VolumeProfileDocument document, string typeName)
    {
        return new AddComponentCommand(document, typeName);
    }

    /// <summary>オーバーライドを外す。Undo で、同じ位置に、外す前の中身のまま戻る。</summary>
    public static IUndoableCommand RemoveComponent(VolumeProfileDocument document, string typeName)
    {
        return new RemoveComponentCommand(document, typeName);
    }

    /// <summary>
    /// 外部で書き換えられたファイルの内容を、編集として取り込む。Undo で、取り込む前の中身に戻る。
    /// <paramref name="loaded"/> の中身は複製して使う。
    /// </summary>
    public static IUndoableCommand ReplaceContent(VolumeProfileDocument document, VolumeProfileDocument loaded)
    {
        return new ReplaceContentCommand(document, loaded);
    }

    [EditorCommand("VolumeProfile.ReplaceContent")]
    private sealed class ReplaceContentCommand : IUndoableCommand
    {
        private readonly VolumeProfileDocument _document;
        private readonly VolumeProfileDocument _loaded;
        private (List<VolumeComponentData> Components, List<KeyValuePair<string, YamlNode>> Extras)? _old;

        public ReplaceContentCommand(VolumeProfileDocument document, VolumeProfileDocument loaded)
        {
            _document = document;
            _loaded = loaded;
        }

        public string Name => $"Reload {_document.Name}";

        public void Do()
        {
            _old = _document.ReplaceContent(_loaded.Components, _loaded.Extras);
        }

        public void Undo()
        {
            var old = _old ?? throw new InvalidOperationException("Do の前に Undo はできない");
            _ = _document.ReplaceContent(old.Components, old.Extras);
        }
    }

    [EditorCommand("VolumeProfile.SetParameter")]
    private sealed class SetParameterCommand : IMergeableCommand
    {
        private readonly VolumeProfileDocument _document;
        private readonly string _typeName;
        private readonly string _field;
        private readonly bool? _overrideState;
        private readonly bool _changeValue;
        private JsonNode? _value;
        private VolumeParameterData? _old;

        public SetParameterCommand(
            VolumeProfileDocument document, string typeName, string field, bool? overrideState, bool changeValue, JsonNode? value)
        {
            _document = document;
            _typeName = typeName;
            _field = field;
            _overrideState = overrideState;
            _changeValue = changeValue;
            _value = value;
        }

        public string Name => $"Set {_typeName}.{_field}";

        public void Do()
        {
            _old = _document.SetParameter(_typeName, _field, _overrideState, _changeValue, _value);
        }

        public void Undo()
        {
            _document.RestoreParameter(_typeName, _field, _old ?? throw new InvalidOperationException("Do の前に Undo はできない"));
        }

        /// <summary>同じパラメータの、同じ種類の続けての変更（スライダーのドラッグ）なら、新しい値だけを取り込む。</summary>
        bool IMergeableCommand.TryMerge(IUndoableCommand next)
        {
            if (next is not SetParameterCommand other || !ReferenceEquals(_document, other._document) || _typeName != other._typeName
                || _field != other._field || _overrideState != other._overrideState || _changeValue != other._changeValue)
            {
                return false;
            }
            _value = other._value;
            return true;
        }
    }

    [EditorCommand("VolumeProfile.SetActive")]
    private sealed class SetActiveCommand : IUndoableCommand
    {
        private readonly VolumeProfileDocument _document;
        private readonly string _typeName;
        private readonly bool _active;
        private bool _old;

        public SetActiveCommand(VolumeProfileDocument document, string typeName, bool active)
        {
            _document = document;
            _typeName = typeName;
            _active = active;
        }

        public string Name => $"Set {_typeName} Active";

        public void Do()
        {
            _old = _document.SetActive(_typeName, _active);
        }

        public void Undo()
        {
            _ = _document.SetActive(_typeName, _old);
        }
    }

    [EditorCommand("VolumeProfile.AddComponent")]
    private sealed class AddComponentCommand : IUndoableCommand
    {
        private readonly VolumeProfileDocument _document;
        private readonly string _typeName;

        public AddComponentCommand(VolumeProfileDocument document, string typeName)
        {
            _document = document;
            _typeName = typeName;
        }

        public string Name => $"Add {_typeName}";

        public void Do()
        {
            _document.InsertComponent(_document.CreateDefault(_typeName));
        }

        public void Undo()
        {
            _ = _document.RemoveComponent(_typeName);
        }
    }

    [EditorCommand("VolumeProfile.RemoveComponent")]
    private sealed class RemoveComponentCommand : IUndoableCommand
    {
        private readonly VolumeProfileDocument _document;
        private readonly string _typeName;
        private int _index;
        private VolumeComponentData? _removed;

        public RemoveComponentCommand(VolumeProfileDocument document, string typeName)
        {
            _document = document;
            _typeName = typeName;
        }

        public string Name => $"Remove {_typeName}";

        public void Do()
        {
            (_index, _removed) = _document.RemoveComponent(_typeName);
        }

        public void Undo()
        {
            _document.InsertComponent(_removed ?? throw new InvalidOperationException("Do の前に Undo はできない"), _index);
        }
    }
}

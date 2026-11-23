using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// メモリ上の Volume Profile（13_Volume §3.2、25_Inspector 3.4 節）。編集はここに入れ、ファイルに書くのは <see cref="Save"/> のとき。
/// 編集で未保存マーク（<see cref="DisplayName"/> の *）が付く。編集は <see cref="VolumeProfileCommands"/> の Undo のコマンドで行う（FR-EDT-08）ので、
/// 変更の操作は internal。
/// コンポーネントは型の名前とパラメータの汎用の入れ物で持ち、型情報（<see cref="SchemaDocument.VolumeOverrides"/>）で検証する。
/// </summary>
public sealed class VolumeProfileDocument : ISavableAsset
{
    private readonly List<VolumeComponentData> _components = [];
    private long _revision;
    private long _savedRevision;

    /// <param name="schema">型情報。オーバーライドの型は <see cref="SchemaDocument.VolumeOverrides"/>。</param>
    /// <param name="path">ファイルのパス。まだ無いとき（新しい Profile）は null。</param>
    public VolumeProfileDocument(SchemaDocument schema, string? path = null)
    {
        Schema = schema;
        Path = path;
    }

    public SchemaDocument Schema { get; }

    public string? Path { get; }

    /// <summary>追加の順（ファイルの components の並び）。</summary>
    public IReadOnlyList<VolumeComponentData> Components => _components;

    /// <summary>Profile 自身のドキュメントにある、知らない項目（書き戻すために持つ）。</summary>
    internal List<KeyValuePair<string, YamlNode>> Extras { get; } = [];

    public string Name => Path is null ? "Untitled" : System.IO.Path.GetFileNameWithoutExtension(Path);

    /// <summary>未保存のとき、名前のあとに * を付けた名前。</summary>
    public string DisplayName => IsDirty ? Name + "*" : Name;

    public bool IsDirty => _revision != _savedRevision;

    public event EventHandler? DirtyChanged;

    /// <summary>ファイルに書いたあと（<see cref="Save"/>）。ファイル監視が、自分の書き込みを無視するために使う（FR-PRJ-03）。</summary>
    public event EventHandler? Saved;

    /// <summary>内容が変わったとき（編集、Undo、Redo）。</summary>
    public event EventHandler? Changed;

    public VolumeComponentData? Find(string typeName)
    {
        return _components.FirstOrDefault(component => component.TypeName == typeName);
    }

    /// <summary>ファイルに書き、未保存の印を消す。</summary>
    /// <exception cref="InvalidOperationException">パスが無い。</exception>
    public void Save()
    {
        var path = Path ?? throw new InvalidOperationException("パスの無い Profile は保存できない");
        var text = VolumeProfileSerializer.Write(this);
        var directory = System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(path));
        if (!string.IsNullOrEmpty(directory))
        {
            Directory.CreateDirectory(directory);
        }
        // 書きかけのファイルを残さないよう、横に書いてから置き換える。
        var temporary = path + ".tmp";
        File.WriteAllText(temporary, text, new UTF8Encoding(false));
        File.Move(temporary, path, overwrite: true);
        MarkSaved();
        Saved?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>いまの内容を、保存済みとする。</summary>
    internal void MarkSaved()
    {
        var wasDirty = IsDirty;
        _savedRevision = _revision;
        if (wasDirty)
        {
            RaiseDirtyChanged();
        }
    }

    /// <summary>
    /// まだファイルが無い Profile（Inspector の New / Clone が作ったもの）に、未保存の印を付ける。
    /// 内容を編集しなくても、保存の操作（Ctrl+S）でファイルに書かれるようにする。
    /// </summary>
    internal void MarkUnsaved()
    {
        Edited();
    }

    /// <summary>
    /// 中身を複製した、別のパスの Profile（Inspector の Clone）。コンポーネントも、知らない項目も複製して持つ。
    /// ファイルはまだ無いので、未保存の印が付く。
    /// </summary>
    internal VolumeProfileDocument CloneTo(string path)
    {
        var copy = new VolumeProfileDocument(Schema, path);
        foreach (var component in _components)
        {
            copy._components.Add(component.Clone());
        }
        copy.Extras.AddRange(Extras);
        copy.MarkUnsaved();
        return copy;
    }

    /// <summary>
    /// 中身（コンポーネントと知らない項目）を、別の Profile の複製に入れ替えて、前の中身を返す（外部の変更の取り込みと、その Undo。FR-PRJ-03）。
    /// 編集の 1 つとして数える（未保存の印が付く。ファイルと同じ内容を取り込んだときは、呼び出し側が <see cref="MarkSaved"/> する）。
    /// </summary>
    internal (List<VolumeComponentData> Components, List<KeyValuePair<string, YamlNode>> Extras) ReplaceContent(
        IReadOnlyList<VolumeComponentData> components, IReadOnlyList<KeyValuePair<string, YamlNode>> extras)
    {
        var old = (_components.ToList(), Extras.ToList());
        _components.Clear();
        _components.AddRange(components.Select(component => component.Clone()));
        Extras.Clear();
        Extras.AddRange(extras);
        Edited();
        return old;
    }

    /// <summary>読み込み用。未保存の印を付けずに、末尾に足す。</summary>
    internal void AddLoaded(VolumeComponentData component)
    {
        _components.Add(component);
    }

    /// <summary>型情報の既定値で、パラメータを全部持つコンポーネントを作る（追加はしない）。</summary>
    /// <exception cref="ArgumentException">型情報（volumeOverrides）に無い型。</exception>
    internal VolumeComponentData CreateDefault(string typeName)
    {
        var schema = Schema.FindVolumeOverride(typeName)
            ?? throw new ArgumentException($"型情報に無いオーバーライド: {typeName}", nameof(typeName));
        var component = new VolumeComponentData(typeName, known: true);
        foreach (var field in schema.Fields)
        {
            component.SetParameter(field.Name, DefaultParameter(Schema, field));
        }
        return component;
    }

    /// <summary>
    /// 型情報の既定値（<c>{"override", "value"}</c>）。値は、編集した値と同じ正規の形（32 bit の float）にする
    /// （ファイルに書いて読み戻した値と、メモリ上の値を、完全に一致させるため）。
    /// </summary>
    /// <exception cref="ArgumentException">既定値が型情報の型と合わない（型情報の誤り）。</exception>
    internal static VolumeParameterData DefaultParameter(SchemaDocument schema, FieldSchema field)
    {
        var overrideState = field.DefaultValue?["override"]?.GetValue<bool>() ?? false;
        return new VolumeParameterData(overrideState, VolumeParameterValues.Normalize(schema, field, field.DefaultValue?["value"]));
    }

    /// <summary>末尾（<paramref name="index"/> が null のとき）か、指した位置に足す。</summary>
    /// <exception cref="InvalidOperationException">同じ型をすでに持っている。</exception>
    internal void InsertComponent(VolumeComponentData component, int? index = null)
    {
        if (Find(component.TypeName) is not null)
        {
            throw new InvalidOperationException($"すでに持っているオーバーライド: {component.TypeName}");
        }
        _components.Insert(index ?? _components.Count, component);
        Edited();
    }

    /// <summary>外した位置と中身を返す（Undo が戻すため）。</summary>
    /// <exception cref="KeyNotFoundException">持っていない型。</exception>
    internal (int Index, VolumeComponentData Component) RemoveComponent(string typeName)
    {
        var index = _components.FindIndex(component => component.TypeName == typeName);
        if (index < 0)
        {
            throw new KeyNotFoundException($"持っていないオーバーライド: {typeName}");
        }
        var removed = _components[index];
        _components.RemoveAt(index);
        Edited();
        return (index, removed);
    }

    /// <summary>有効チェックを書き換えて、前の値を返す。</summary>
    internal bool SetActive(string typeName, bool active)
    {
        var component = Require(typeName);
        var old = component.Active;
        component.Active = active;
        Edited();
        return old;
    }

    /// <summary>
    /// override と値を書き換えて、前の状態を返す。<paramref name="overrideState"/> が null なら override は変えず、
    /// <paramref name="changeValue"/> が偽なら値は変えない。値は検証して正規の形（<see cref="VolumeParameterValues"/>）にする。
    /// </summary>
    /// <exception cref="KeyNotFoundException">コンポーネントかパラメータが無い。</exception>
    /// <exception cref="ArgumentException">値の形が型情報と合わない（何も変えない）。</exception>
    internal VolumeParameterData SetParameter(string typeName, string field, bool? overrideState, bool changeValue, JsonNode? value)
    {
        var parameter = RequireParameter(typeName, field, out var fieldSchema);
        var normalized = changeValue ? VolumeParameterValues.Normalize(Schema, fieldSchema, value) : null;
        var old = parameter.Clone();
        if (overrideState is { } state)
        {
            parameter.OverrideState = state;
        }
        if (changeValue)
        {
            parameter.Value = normalized;
        }
        Edited();
        return old;
    }

    /// <summary>パラメータを、控えておいた状態に戻す（Undo）。</summary>
    internal void RestoreParameter(string typeName, string field, VolumeParameterData state)
    {
        var parameter = RequireParameter(typeName, field, out _);
        parameter.OverrideState = state.OverrideState;
        parameter.Value = state.Value?.DeepClone();
        Edited();
    }

    /// <summary>型情報と合わない値の説明の並び。問題が無ければ空。</summary>
    public IReadOnlyList<string> Validate()
    {
        var problems = new List<string>();
        foreach (var component in _components.Where(component => component.IsKnown))
        {
            var schema = Schema.FindVolumeOverride(component.TypeName);
            if (schema is null)
            {
                problems.Add($"型情報に無いオーバーライド: {component.TypeName}");
                continue;
            }
            foreach (var (name, parameter) in component.Parameters)
            {
                var field = schema.FindField(name);
                if (field is null)
                {
                    problems.Add($"{component.TypeName}.{name}: 型情報に無いフィールド");
                    continue;
                }
                try
                {
                    _ = VolumeParameterValues.Normalize(Schema, field, parameter.Value);
                }
                catch (ArgumentException exception)
                {
                    problems.Add($"{component.TypeName}.{exception.Message}");
                }
            }
        }
        return problems;
    }

    private VolumeComponentData Require(string typeName)
    {
        return Find(typeName) ?? throw new KeyNotFoundException($"持っていないオーバーライド: {typeName}");
    }

    private VolumeParameterData RequireParameter(string typeName, string field, out FieldSchema fieldSchema)
    {
        var component = Require(typeName);
        fieldSchema = Schema.FindVolumeOverride(typeName)?.FindField(field)
            ?? throw new KeyNotFoundException($"{typeName} に無いパラメータ: {field}");
        return component.Parameters.TryGetValue(field, out var parameter)
            ? parameter
            : throw new KeyNotFoundException($"{typeName} に無いパラメータ: {field}");
    }

    private void Edited()
    {
        var wasDirty = IsDirty;
        _revision++;
        Changed?.Invoke(this, EventArgs.Empty);
        if (wasDirty != IsDirty)
        {
            RaiseDirtyChanged();
        }
    }

    private void RaiseDirtyChanged()
    {
        DirtyChanged?.Invoke(this, EventArgs.Empty);
    }
}

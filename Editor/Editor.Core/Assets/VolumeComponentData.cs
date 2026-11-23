using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Profile の中のオーバーライド 1 つ。型の名前と、パラメータ（フィールド名から override と値への表）の汎用の入れ物で持ち、
/// 型情報で検証する（D-ECS-08 と同じ考え方）。
/// 型情報に無い型は中身を読まずにそのまま持ち（<see cref="IsKnown"/> が偽）、型情報にある型の知らないパラメータも持ち、
/// 保存のときに書き戻す（21_通信と同期 3.4 節）。
/// </summary>
public sealed class VolumeComponentData
{
    private readonly Dictionary<string, VolumeParameterData> _parameters = [];

    internal VolumeComponentData(string typeName, bool known)
    {
        TypeName = typeName;
        IsKnown = known;
    }

    public string TypeName { get; }

    /// <summary>型情報にある型か。偽のときは、パラメータは空で、本体は <see cref="Opaque"/>。</summary>
    public bool IsKnown { get; }

    /// <summary>ファイルの <c>m_Active</c>（コンポーネントの有効チェック）。</summary>
    public bool Active { get; internal set; } = true;

    public IReadOnlyDictionary<string, VolumeParameterData> Parameters => _parameters;

    /// <summary>型情報に無い型の本体（クラス ID、版、項目）。型情報にある型は null。</summary>
    internal OpaqueBody? Opaque { get; set; }

    /// <summary>型情報にある型の、型情報に無い項目（書き戻すために持つ）。</summary>
    internal List<KeyValuePair<string, YamlNode>> Extras { get; } = [];

    internal void SetParameter(string field, VolumeParameterData parameter)
    {
        _parameters[field] = parameter;
    }

    /// <summary>値を複製した、別の入れ物にする。Undo が持つ。</summary>
    public VolumeComponentData Clone()
    {
        var copy = new VolumeComponentData(TypeName, IsKnown) { Active = Active, Opaque = Opaque };
        foreach (var (name, parameter) in _parameters)
        {
            copy._parameters[name] = parameter.Clone();
        }
        copy.Extras.AddRange(Extras);
        return copy;
    }
}

/// <summary>型情報に無い型のドキュメントの本体。木は読み取り専用として共有する。</summary>
internal sealed record OpaqueBody(
    int ClassId, string TopKey, int SerializedVersion, long FileId, IReadOnlyList<KeyValuePair<string, YamlNode>> Entries);

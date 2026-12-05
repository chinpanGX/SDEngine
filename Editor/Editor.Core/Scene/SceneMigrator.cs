using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Scene;

/// <summary>移行できないシーンのファイル（移行の段が無い、ファイルの版が現行より新しい）。</summary>
public sealed class SceneMigrationException : Exception
{
    public SceneMigrationException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// 移行の 1 段が書き換える、1 つのドキュメントの本文（<c>GameObject:</c> や <c>Transform:</c> の下の鍵と値）。
/// 型の意味は知らず、鍵と値の文字列だけを扱う（<c>m_Intensity: 2</c> の <c>m_Intensity</c> と <c>2</c>）。
/// 段が足りない操作は、ここに足す。
/// </summary>
public sealed class MigrationDocument
{
    private readonly YamlNode _body;

    internal MigrationDocument(YamlNode body)
    {
        _body = body;
    }

    public bool Has(string key)
    {
        return _body.Get(key) is not null;
    }

    /// <summary>1 つの値（スカラー）の文字列。鍵が無い、または 1 つの値でないときは null。</summary>
    public string? GetText(string key)
    {
        return _body.GetText(key);
    }

    /// <summary>鍵があれば値を替え、無ければ末尾に足す。<paramref name="text"/> は、引用符なしの値の文字列。</summary>
    public void SetScalar(string key, string text)
    {
        var node = YamlNode.Scalar(text);
        for (var index = 0; index < _body.Entries.Count; index++)
        {
            if (_body.Entries[index].Key == key)
            {
                _body.Entries[index] = new(key, node);
                return;
            }
        }
        _body.Entries.Add(new(key, node));
    }

    /// <summary>鍵を消す。無ければ false。</summary>
    public bool Remove(string key)
    {
        var index = _body.Entries.FindIndex(entry => entry.Key == key);
        if (index < 0)
        {
            return false;
        }
        _body.Entries.RemoveAt(index);
        return true;
    }

    /// <summary>鍵の名前を、値と位置を残したまま替える。<paramref name="oldKey"/> が無い、または <paramref name="newKey"/> がすでにあれば false。</summary>
    public bool Rename(string oldKey, string newKey)
    {
        var index = _body.Entries.FindIndex(entry => entry.Key == oldKey);
        if (index < 0 || Has(newKey))
        {
            return false;
        }
        _body.Entries[index] = new(newKey, _body.Entries[index].Value);
        return true;
    }
}

/// <summary>型の <c>serializedVersion</c> を <see cref="FromVersion"/> から 1 つ上げる、移行の 1 段。</summary>
/// <param name="TypeName">型の名前（<c>Transform</c>、<c>Light</c>、<c>EntityInfo</c>（GameObject のドキュメント）など）。</param>
public sealed record SceneMigrationStep(string TypeName, int FromVersion, Action<MigrationDocument> Apply);

/// <summary>
/// シーンのファイルの古い版を、1 段ずつ現行の版に移す。移行は型ごと（ドキュメントの <c>serializedVersion</c> ごと）に、
/// エディタだけで行う。ランタイムは現行の版だけを読む（古い版ならエラーで終わる）。
/// 型の <c>serializedVersion</c> を上げるときは、その型の「1 つ前の版 → 次の版」の段をここに登録し、1 つ前の版の見本ファイルを
/// <c>Tests/</c> に置く。最初の版には、実際の型の段は無い。段の仕組みはテストが、テスト用の古い版（0 → 1）で確かめる。
/// </summary>
public sealed class SceneMigrator
{
    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";
    private const int GameObjectClassId = 1;
    private const int TransformClassId = 4;
    private const int RenderSettingsClassId = 104;
    private const int ScriptClassId = 114;

    private readonly Dictionary<(string TypeName, int FromVersion), SceneMigrationStep> _steps = [];

    /// <param name="steps">登録する段。同じ型の同じ版の段が 2 つあるときは <see cref="ArgumentException"/>。</param>
    public SceneMigrator(IEnumerable<SceneMigrationStep>? steps = null)
    {
        foreach (var step in steps ?? [])
        {
            if (!_steps.TryAdd((step.TypeName, step.FromVersion), step))
            {
                throw new ArgumentException($"同じ段が 2 つある: {step.TypeName} の {step.FromVersion}", nameof(steps));
            }
        }
    }

    /// <summary>エディタが使う、実際の型の段（最初の版では無い）。</summary>
    public static SceneMigrator Default { get; } = new();

    /// <summary>
    /// 古い版のドキュメントを、現行の版まで 1 段ずつ移す。移すものが無ければ、同じ文字列をそのまま返す（<paramref name="changed"/> は偽）。
    /// 型情報に無い型のドキュメントは、版を見ずに、そのまま残す。
    /// </summary>
    /// <exception cref="SceneMigrationException">移行の段が無い、ファイルの版が現行より新しい。</exception>
    /// <exception cref="SceneYamlException">ファイルの形が違う。</exception>
    public string Migrate(string yaml, SchemaDocument schema, out bool changed)
    {
        var documents = SceneYaml.SplitDocuments(yaml);
        changed = false;
        foreach (var document in documents)
        {
            if (document.ClassId == RenderSettingsClassId || document.Stripped || Resolve(document, schema) is not { } known)
            {
                continue;
            }
            var current = known.SerializedVersion;
            if (document.Body.GetText("serializedVersion") is not { } text
                || !int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var version))
            {
                throw new SceneYamlException("serializedVersion が無い", document.Line);
            }
            if (version > current)
            {
                throw new SceneMigrationException(
                    $"{known.TypeName} の serializedVersion（{version}）が、このエディタの現行の版（{current}）より新しい", document.Line);
            }
            if (version == current)
            {
                continue;
            }

            var body = new MigrationDocument(document.Body);
            for (; version < current; version++)
            {
                if (!_steps.TryGetValue((known.TypeName, version), out var step))
                {
                    throw new SceneMigrationException(
                        $"{known.TypeName} の serializedVersion {version} から {version + 1} への移行の段が無い", document.Line);
                }
                step.Apply(body);
                body.SetScalar("serializedVersion", (version + 1).ToString(CultureInfo.InvariantCulture));
            }
            changed = true;
        }
        return changed ? Emit(documents) : yaml;
    }

    /// <summary>
    /// 読み込んだシーンの、パスで保存した参照（Volume の <c>profile</c>）を GUID に直す。
    /// 読み込みの置き換えなので、変更の通知も未保存の印も付けない。戻り値は、替えた数。<paramref name="database"/> が無ければ何もしない。
    /// </summary>
    public static int MigrateReferences(SceneDocument scene, AssetDatabase? database)
    {
        return database is null ? 0 : PathReferenceMigration.MigrateVolumeProfileReferences(scene, database);
    }

    // ドキュメントの型を型情報で引く（SceneYaml.ReadComponent と同じ決め方）。型情報に無ければ null。
    private static ComponentSchema? Resolve(SceneYaml.Document document, SchemaDocument schema)
    {
        return document.ClassId switch
        {
            GameObjectClassId => schema.FindComponent("EntityInfo"),
            TransformClassId => schema.FindComponent("Transform"),
            ScriptClassId => document.Body.GetText("m_TypeName") is { } typeName ? schema.FindComponent(typeName) : null,
            _ => schema.Components.FirstOrDefault(
                component => component.ClassId == document.ClassId && component.TypeName is not ("Transform" or "EntityInfo")),
        };
    }

    private static string Emit(List<SceneYaml.Document> documents)
    {
        var builder = new StringBuilder(Header);
        foreach (var document in documents)
        {
            builder.Append(CultureInfo.InvariantCulture, $"--- !u!{document.ClassId} &{document.FileId}{(document.Stripped ? " stripped" : string.Empty)}\n");
            builder.Append(document.TopKey).Append(":\n");
            YamlTree.EmitEntries(builder, document.Body.Entries, 2);
        }
        return builder.ToString();
    }
}

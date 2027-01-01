using System.Numerics;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Cli;

/// <summary>1 回の操作の環境。プロジェクトのフォルダ、型情報、パスの解決、シーンの読み書き、JSON の書き出し。</summary>
public sealed class CliContext
{
    /// <summary>書き出す JSON の入れ子の上限。System.Text.Json の既定と同じで、これより深いと、受け取る側も読めない。</summary>
    internal const int MaxJsonDepth = 64;

    private static readonly JsonSerializerOptions s_json = new()
    {
        MaxDepth = MaxJsonDepth,
        WriteIndented = false,
        // 日本語のパスを \uXXXX にしない。
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
    };

    private readonly CliArguments _arguments;
    private SchemaDocument? _schema;
    private AssetDatabase? _database;
    private bool _databaseCreated;

    public CliContext(CliArguments arguments)
    {
        _arguments = arguments;
        ProjectRoot = Path.GetFullPath(arguments.Get("project") ?? Environment.CurrentDirectory);
        if (!Directory.Exists(ProjectRoot))
        {
            throw new CliException($"プロジェクトのフォルダが無い: {ProjectRoot}");
        }
    }

    public string ProjectRoot { get; }

    /// <summary>操作の途中の警告（エディタではログやダイアログに出すもの）を出す先。<see cref="CliApp"/> が標準エラーにつなぐ。</summary>
    public Action<string> Warn { get; init; } = _ => { };

    public SchemaDocument Schema => _schema ??= LoadSchema();

    public SceneSerializer SceneSerializer => new(Schema, database: Database);

    /// <summary>
    /// 資産の表。エディタを開いたときと同じく、<c>.meta</c> の無いファイルに作ってから使う。
    /// <c>Assets/</c> の無いフォルダでは null。
    /// </summary>
    public AssetDatabase? Database
    {
        get
        {
            if (!_databaseCreated)
            {
                _databaseCreated = true;
                if (Directory.Exists(Path.Combine(ProjectRoot, "Assets")))
                {
                    _database = new AssetDatabase(ProjectRoot);
                    _database.Refresh();
                }
            }
            return _database;
        }
    }

    /// <summary>引数のパス（プロジェクトからの相対か絶対）を絶対パスにする。</summary>
    public string Resolve(string path) => Path.GetFullPath(Path.Combine(ProjectRoot, path));

    /// <summary>エンティティ ID（32 桁の小文字の 16 進数）を読む。形が違えば <see cref="CliException"/>（操作の失敗）。</summary>
    public static EntityId ParseEntityId(string text)
    {
        return EntityId.TryParse(text, out var id) ? id : throw new CliException($"エンティティ ID の形が違う: {text}");
    }

    /// <summary>シーンにあるエンティティの ID を読む。形が違うか、シーンに無ければ <see cref="CliException"/>。</summary>
    public static EntityId RequireEntity(SceneDocument scene, string text)
    {
        var id = ParseEntityId(text);
        return scene.Contains(id) ? id : throw new CliException($"エンティティが無い: {text}");
    }

    /// <summary><c>[x,y,z]</c> の JSON を読む。形が違えば <see cref="CliException"/>。</summary>
    public static Vector3 ParseVector3(string text)
    {
        float[]? values = null;
        try
        {
            values = JsonSerializer.Deserialize<float[]>(text);
        }
        catch (JsonException)
        {
            // 下の例外にまとめる。
        }
        return values is { Length: 3 } ? new Vector3(values[0], values[1], values[2])
            : throw new CliException($"[x,y,z] の形が違う: {text}");
    }

    /// <summary>出力のパスの形（プロジェクトからの相対、<c>/</c> 区切り）。</summary>
    public string Display(string fullPath) => Path.GetRelativePath(ProjectRoot, fullPath).Replace('\\', '/');

    /// <summary>書き込む先。<c>--out</c> があればそこ、無ければ元のファイル。</summary>
    public string OutputPath(string sourcePath)
    {
        return _arguments.Get("out") is { } output ? Resolve(output) : sourcePath;
    }

    /// <summary>シーンを読む。無いファイルは <see cref="CliException"/>。</summary>
    public (SceneDocument Scene, SceneLoadResult Result) LoadScene(string fullPath)
    {
        if (!File.Exists(fullPath))
        {
            throw new CliException($"ファイルが無い: {fullPath}");
        }
        var scene = new SceneDocument();
        var result = SceneSerializer.Load(fullPath, scene, Database);
        return (scene, result);
    }

    /// <summary>シーンを書き込む先（<see cref="OutputPath"/>）に保存し、書いたパスを返す。</summary>
    public string SaveScene(SceneDocument scene, string sourcePath)
    {
        var target = OutputPath(sourcePath);
        SceneSerializer.Save(scene, target);
        return target;
    }

    /// <summary>JSON を 1 つ、インデントなしで書き、最後に改行を書く。</summary>
    public static void WriteJson(TextWriter output, JsonNode node)
    {
        output.Write(node.ToJsonString(s_json));
        output.Write('\n');
    }

    private SchemaDocument LoadSchema()
    {
        var path = Path.Combine(AppContext.BaseDirectory, "schema.json");
        if (!File.Exists(path))
        {
            throw new CliException($"schema.json が無い: {path}");
        }
        try
        {
            return SchemaDocument.Load(path, ProjectRoot);
        }
        catch (Exception e) when (e is JsonException or InvalidDataException)
        {
            throw new CliException($"schema.json を読めない（{SchemaDocument.ProjectSchemaPath(ProjectRoot)}）: {e.Message}");
        }
    }
}

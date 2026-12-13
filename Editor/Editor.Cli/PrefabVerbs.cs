using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Cli;

/// <summary>
/// Prefab の操作（<c>prefab</c> のグループ）。エディタと同じクラス（<see cref="PrefabCreator"/>、<see cref="PrefabInstantiator"/>、
/// <see cref="PrefabApplyRevert"/>、<see cref="PrefabUnpacker"/>）を呼ぶ。Prefab のファイルはそれらのクラスが書き、シーンはここで保存する。
/// 操作ができなかったときは <see cref="CliException"/> にして、シーンを書かない。
/// </summary>
public static class PrefabVerbs
{
    /// <summary>
    /// <c>prefab create &lt;シーン&gt; &lt;ID&gt; &lt;フォルダ&gt; [--variant]</c>: Hierarchy から Project へのドラッグと同じく Prefab を作り、
    /// 元のエンティティをインスタンスにする。エンティティがすでにインスタンスなら、既定は Original Prefab で、<c>--variant</c> で Variant。
    /// </summary>
    public static JsonNode Create(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var database = RequireDatabase(context);
        var (scene, _) = context.LoadScene(source);
        var id = CliContext.RequireEntity(scene, arguments.Positionals[1]);
        var folder = context.Display(context.Resolve(arguments.Positionals[2]));
        var choice = new FixedChoice(arguments.Has("variant") ? PrefabCreateKind.Variant : PrefabCreateKind.Original);
        var created = new PrefabCreator(scene, new UndoStack(), database, context.Schema, choice, context.Warn).CreateFromEntities([id], folder);
        if (created is not [var asset])
        {
            throw new CliException($"Prefab を作れなかった: {arguments.Positionals[1]}");
        }
        context.SaveScene(scene, source);
        return AssetJson(asset);
    }

    /// <summary><c>prefab variant &lt;Prefab&gt;</c>: Project の Create の Prefab Variant と同じく、同じフォルダに「名前 Variant」で作る。</summary>
    public static JsonNode Variant(CliContext context, CliArguments arguments)
    {
        var database = RequireDatabase(context);
        var path = PrefabPath(context, database, arguments.Positionals[0]);
        var target = Path.ChangeExtension(path, null) + PrefabCreator.VariantSuffix + ".prefab";
        var created = new PrefabCreator(new SceneDocument(), new UndoStack(), database, context.Schema, warn: context.Warn).CreateVariant(path, target)
            ?? throw new CliException($"Prefab Variant を作れなかった: {arguments.Positionals[0]}");
        return AssetJson(created);
    }

    /// <summary>
    /// <c>prefab place &lt;シーン&gt; &lt;Prefab&gt; [--parent &lt;ID&gt;] [--position &lt;[x,y,z]&gt;]</c>: Hierarchy へのドロップと同じくインスタンスを置く。
    /// </summary>
    public static JsonNode Place(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var database = RequireDatabase(context);
        var guid = PrefabGuid(context, database, arguments.Positionals[1]);
        Vector3? position = arguments.Get("position") is { } positionText ? CliContext.ParseVector3(positionText) : null;
        var (scene, _) = context.LoadScene(source);
        EntityId? parent = arguments.Get("parent") is { } parentText ? CliContext.RequireEntity(scene, parentText) : null;
        var id = new PrefabInstantiator(scene, new SelectionService(), new UndoStack(), database, context.Schema, context.Warn)
            .Place(guid, parent, position)
            ?? throw new CliException($"Prefab を置けなかった: {arguments.Positionals[1]}");
        context.SaveScene(scene, source);
        return new JsonObject { ["id"] = id.ToString() };
    }

    /// <summary><c>prefab overrides &lt;シーン&gt; &lt;ID&gt;</c>: Inspector の Overrides の一覧と同じ項目を返す（ファイルは変えない）。</summary>
    public static JsonNode Overrides(CliContext context, CliArguments arguments)
    {
        var database = RequireDatabase(context);
        var (scene, _) = context.LoadScene(context.Resolve(arguments.Positionals[0]));
        var id = CliContext.RequireEntity(scene, arguments.Positionals[1]);
        var prefabs = new PrefabApplyRevert(scene, new UndoStack(), database, context.Schema, context.Warn);
        var items = new OverridesListViewModel(scene, id, prefabs, context.Schema).Items.Select(item => (JsonNode)new JsonObject
        {
            ["label"] = item.Label,
            ["id"] = item.AutomationId,
            ["values"] = new JsonArray([.. item.Values.Select(value => (JsonNode)new JsonObject
            {
                ["name"] = value.Name,
                ["original"] = value.Original,
                ["current"] = value.Current,
            })]),
        });
        return new JsonObject { ["items"] = new JsonArray([.. items]) };
    }

    /// <summary>
    /// <c>prefab apply &lt;シーン&gt; &lt;ID&gt; [--component &lt;型&gt; | --field &lt;型&gt;.&lt;フィールド&gt; | --added] [--to &lt;Prefab&gt;]</c>:
    /// Inspector と同じ Apply。オプションが無ければすべて。<c>--added</c> は <c>&lt;ID&gt;</c> を足したエンティティとして入れる。
    /// </summary>
    public static JsonNode Apply(CliContext context, CliArguments arguments)
    {
        return ApplyOrRevert(context, arguments, apply: true);
    }

    /// <summary><c>prefab revert &lt;シーン&gt; &lt;ID&gt; [--component &lt;型&gt; | --field &lt;型&gt;.&lt;フィールド&gt; | --added]</c>: Inspector と同じ Revert。</summary>
    public static JsonNode Revert(CliContext context, CliArguments arguments)
    {
        return ApplyOrRevert(context, arguments, apply: false);
    }

    /// <summary><c>prefab unpack &lt;シーン&gt; &lt;ID&gt; [--completely]</c>: Hierarchy の Unpack と Unpack Completely。</summary>
    public static JsonNode Unpack(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, _) = context.LoadScene(source);
        var id = CliContext.RequireEntity(scene, arguments.Positionals[1]);
        var unpacker = new PrefabUnpacker(scene, new UndoStack());
        var done = arguments.Has("completely") ? unpacker.UnpackCompletely([id]) : unpacker.Unpack([id]);
        if (!done)
        {
            throw new CliException($"Prefab のインスタンスでない: {arguments.Positionals[1]}");
        }
        return new JsonObject { ["path"] = context.Display(context.SaveScene(scene, source)) };
    }

    /// <summary><c>prefab list</c>: プロジェクトの Prefab をパスの順に返す。<c>variantOf</c> は Variant の元の Prefab の GUID（Variant でなければ null）。</summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        var database = RequireDatabase(context);
        var load = PrefabSerializer.Loader(database, context.Schema);
        var prefabs = new JsonArray();
        foreach (var path in database.Paths.Where(PrefabInstantiator.IsPrefabPath).Order(StringComparer.Ordinal))
        {
            database.TryGetGuid(path, out var guid);
            prefabs.Add(new JsonObject
            {
                ["path"] = path,
                ["guid"] = guid.ToString(),
                ["variantOf"] = load(guid.ToString())?.Root.PrefabLink?.Instance.SourcePrefab,
            });
        }
        return new JsonObject { ["prefabs"] = prefabs };
    }

    private static JsonObject ApplyOrRevert(CliContext context, CliArguments arguments, bool apply)
    {
        var component = arguments.Get("component");
        var field = arguments.Get("field");
        var added = arguments.Has("added");
        if ((component is null ? 0 : 1) + (field is null ? 0 : 1) + (added ? 1 : 0) > 1)
        {
            throw new CliUsageException("--component、--field、--added は 1 つだけ");
        }
        string? typeName = null;
        string? fieldName = null;
        if (field is not null)
        {
            var dot = field.LastIndexOf('.');
            if (dot <= 0 || dot == field.Length - 1)
            {
                throw new CliException($"--field は <型>.<フィールド>: {field}");
            }
            (typeName, fieldName) = (field[..dot], field[(dot + 1)..]);
        }

        var source = context.Resolve(arguments.Positionals[0]);
        var database = RequireDatabase(context);
        var target = arguments.Get("to") is { } to ? PrefabGuid(context, database, to) : null;
        var (scene, _) = context.LoadScene(source);
        var id = CliContext.RequireEntity(scene, arguments.Positionals[1]);
        var prefabs = new PrefabApplyRevert(scene, new UndoStack(), database, context.Schema, context.Warn);
        var done = (apply, component, fieldName, added) switch
        {
            (true, { } type, _, _) => prefabs.ApplyComponent(id, type, target),
            (false, { } type, _, _) => prefabs.RevertComponent(id, type),
            (true, _, { } name, _) => prefabs.ApplyProperty(id, typeName!, name, target),
            (false, _, { } name, _) => prefabs.RevertProperty(id, typeName!, name),
            (true, _, _, true) => prefabs.ApplyAddedEntity(id, target),
            (false, _, _, true) => prefabs.RevertAddedEntity(id),
            (true, _, _, _) => prefabs.ApplyAll(id, target),
            (false, _, _, _) => prefabs.RevertAll(id),
        };
        if (!done)
        {
            throw new CliException($"{(apply ? "Apply" : "Revert")} できなかった（インスタンスでないか、上書きが無い）: {arguments.Positionals[1]}");
        }
        return new JsonObject { ["path"] = context.Display(context.SaveScene(scene, source)) };
    }

    private static AssetDatabase RequireDatabase(CliContext context)
    {
        return context.Database ?? throw new CliException($"Assets/ が無い: {context.ProjectRoot}");
    }

    // Prefab の引数（パスか GUID）を、プロジェクトからの相対パスにする。表に無い、Prefab でないものは操作の失敗。
    private static string PrefabPath(CliContext context, AssetDatabase database, string value)
    {
        var path = AssetGuid.TryParse(value.Trim(), out _)
            ? database.ResolvePath(value)
            : context.Display(context.Resolve(value));
        return path is not null && PrefabInstantiator.IsPrefabPath(path) && database.TryGetGuid(path, out _)
            ? path
            : throw new CliException($"Prefab が無い: {value}");
    }

    private static string PrefabGuid(CliContext context, AssetDatabase database, string value)
    {
        database.TryGetGuid(PrefabPath(context, database, value), out var guid);
        return guid.ToString();
    }

    private static JsonObject AssetJson(CreatedAsset asset)
    {
        return new JsonObject { ["path"] = asset.Path, ["guid"] = asset.Guid.ToString() };
    }

    // 「Original か Variant か」に、オプションで決まった答えを返す。
    private sealed class FixedChoice(PrefabCreateKind answer) : IPrefabCreateChoice
    {
        public PrefabCreateKind Ask(string entityName) => answer;
    }
}

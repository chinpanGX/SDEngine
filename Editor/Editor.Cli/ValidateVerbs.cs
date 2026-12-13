using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Cli;

/// <summary>シーンの検査（validate）。ファイルには書かない。</summary>
public static class ValidateVerbs
{
    private const string CameraType = "Camera";

    public static JsonNode Validate(CliContext context, CliArguments arguments)
    {
        var path = context.Resolve(arguments.Positionals[0]);
        if (!File.Exists(path))
        {
            throw new CliException($"ファイルが無い: {path}");
        }
        var issues = new JsonArray();

        // 元の Prefab が無いシーンは読み込みが例外になるので、読む前にファイルの文字から元の GUID を拾って調べる。
        var prefabs = PrefabSerializer.Loader(context.Database, context.Schema);
        foreach (var guid in PrefabDependencyGraph.SourcePrefabs(File.ReadAllText(path, Encoding.UTF8)).Distinct(StringComparer.OrdinalIgnoreCase))
        {
            if (prefabs(guid) is null)
            {
                issues.Add(Issue("missingPrefab", null, $"Prefab のインスタンスの元の Prefab が資産の表に無い: {guid}"));
            }
        }
        // 元の Prefab が無いとインスタンスの中身を作れないので、残りの検査（アセット参照とカメラ）はできない。
        if (issues.Count == 0)
        {
            var (scene, _) = context.LoadScene(path);
            var hasCamera = false;
            foreach (var entity in scene.Entities())
            {
                CollectMissingAssets(context, entity, issues);
                hasCamera |= IsEnabledCamera(entity);
            }
            if (!hasCamera)
            {
                issues.Add(Issue("noCamera", null, "有効なカメラが 1 つも無い（ランタイムが描けない）"));
            }
        }
        return new JsonObject { ["ok"] = issues.Count == 0, ["issues"] = issues };
    }

    private static JsonObject Issue(string kind, EntityId? entity, string message)
    {
        return new JsonObject { ["kind"] = kind, ["entity"] = entity?.ToString(), ["message"] = message };
    }

    private static void CollectMissingAssets(CliContext context, EntityData entity, JsonArray issues)
    {
        foreach (var component in entity.Components)
        {
            foreach (var field in context.Schema.FindComponent(component.TypeName)?.Fields ?? [])
            {
                var value = component.Get(field.Name);
                // 並びは、要素が参照のときに要素ごとに見る。
                IEnumerable<JsonNode?> values = field.Element is { } element && value is JsonArray array
                    ? IsAssetReference(element) ? array : []
                    : IsAssetReference(field) ? [value] : [];
                foreach (var guid in values.Select(Guid).Where(guid => guid is not null && !Exists(context.Database, guid)))
                {
                    var issue = Issue("missingAsset", entity.Id, $"{component.TypeName}.{field.Name} の参照先が資産の表に無い: {guid}");
                    issue["component"] = component.TypeName;
                    issue["field"] = field.Name;
                    issues.Add(issue);
                }
            }
        }
    }

    private static bool IsAssetReference(FieldSchema field)
    {
        return field is { FieldType: "ref", Reference: { Kind: ReferenceKind.Asset } };
    }

    // 参照の GUID。None（値が無い、guid が空）は null。
    private static string? Guid(JsonNode? value)
    {
        return value is JsonObject asset && asset["guid"] is JsonValue node && node.TryGetValue<string>(out var guid) && guid.Length > 0
            ? guid
            : null;
    }

    // 内蔵のアセットはファイルが無く、資産の表に載らない。GUID の形でない値は、表に無いものとして扱う。
    private static bool Exists(AssetDatabase? database, string guid)
    {
        return string.Equals(guid, BuiltinAssets.Guid, StringComparison.OrdinalIgnoreCase)
            || (database is not null && AssetGuid.TryParse(guid, out var id) && database.TryGetPath(id, out _));
    }

    // ランタイムの描画の取り出しと同じ条件: Camera が有効で、そのエンティティ自身がアクティブ（Tag は問わない）。
    private static bool IsEnabledCamera(EntityData entity)
    {
        if (entity.FindComponent(CameraType) is not { } camera
            || (camera.Get("enabled") is JsonValue enabled && enabled.TryGetValue<bool>(out var on) && !on))
        {
            return false;
        }
        return entity.FindComponent(EntityInfoView.TypeName) is not { } info || new EntityInfoView(info).IsActive;
    }
}

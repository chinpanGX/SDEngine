using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;

namespace SDEngine.Editor.Cli;

/// <summary>シーンの操作（グループを書かないときの動詞）。</summary>
public static class SceneVerbs
{
    /// <summary><c>save &lt;シーン&gt;</c>: 読み込んで何も変えずに保存する（古い形は今の形にして書く）。</summary>
    public static JsonNode Save(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, result) = context.LoadScene(source);
        var written = context.SaveScene(scene, source);
        return new JsonObject
        {
            ["path"] = context.Display(written),
            ["migrated"] = result.Migrated,
        };
    }

    /// <summary><c>check &lt;シーン&gt;</c>: ファイルを変えずに読み、保存したときに元と同じバイト列になるかを返す。</summary>
    public static JsonNode Check(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, result) = context.LoadScene(source);
        var saved = new UTF8Encoding(false).GetBytes(context.SceneSerializer.Serialize(scene));
        var roundTrip = saved.AsSpan().SequenceEqual(File.ReadAllBytes(source));
        return new JsonObject
        {
            ["path"] = context.Display(source),
            ["entities"] = result.EntityCount,
            ["migrated"] = result.Migrated,
            ["roundTrip"] = roundTrip,
        };
    }

    /// <summary>
    /// <c>list &lt;シーン&gt; [--entity &lt;ID&gt;]</c>: エンティティを Hierarchy の順（根から深さ優先、親の次に子）に並べ、環境の設定と返す。
    /// <c>--entity</c> があれば、そのエンティティ 1 つだけを返す（無い ID は <see cref="CliException"/>）。
    /// </summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        var (scene, _) = context.LoadScene(context.Resolve(arguments.Positionals[0]));
        if (arguments.Get("entity") is { } text)
        {
            var id = CliContext.ParseEntityId(text);
            var found = scene.Find(id) ?? throw new CliException($"エンティティが無い: {text}");
            return new JsonObject { ["entity"] = EntityJson(scene, found) };
        }
        var entities = new JsonArray();
        foreach (var root in scene.Roots)
        {
            Visit(root);
        }
        var environment = scene.Environment;
        return new JsonObject
        {
            ["entities"] = entities,
            ["environment"] = new JsonObject
            {
                ["sunFileId"] = environment.SunFileId,
                ["ambientIntensity"] = environment.AmbientIntensity,
                ["reflectionIntensity"] = environment.ReflectionIntensity,
            },
        };

        void Visit(EntityId id)
        {
            var entity = scene.Find(id)!;
            entities.Add(EntityJson(scene, entity));
            foreach (var child in entity.Children)
            {
                Visit(child);
            }
        }
    }

    private static JsonObject EntityJson(SceneDocument scene, EntityData entity)
    {
        var info = entity.FindComponent(EntityInfoView.TypeName);
        var components = new JsonArray();
        foreach (var component in entity.Components)
        {
            // JsonNode は親を 1 つしか持てないので、写しを入れる。
            var values = new JsonObject();
            foreach (var (field, value) in component.Values)
            {
                values[field] = value?.DeepClone();
            }
            components.Add(new JsonObject { ["type"] = component.TypeName, ["values"] = values });
        }
        return new JsonObject
        {
            ["id"] = entity.Id.ToString(),
            ["name"] = info is null ? null : new EntityInfoView(info).Name,
            ["parent"] = entity.Parent?.ToString(),
            ["children"] = new JsonArray([.. entity.Children.Select(child => (JsonNode)child.ToString())]),
            ["prefab"] = entity.PrefabLink is { } link
                ? new JsonObject { ["source"] = link.Instance.SourcePrefab, ["instanceRoot"] = InstanceRoot(scene, entity, link).ToString() }
                : null,
            ["components"] = components,
        };
    }

    // 同じインスタンスに属する祖先をたどり、いちばん上（親が別のインスタンスか、インスタンスでないか、根）を返す。
    private static EntityId InstanceRoot(SceneDocument scene, EntityData entity, PrefabLink link)
    {
        var root = entity;
        while (root.Parent is { } parentId && scene.Find(parentId) is { } parent
            && ReferenceEquals(parent.PrefabLink?.Instance, link.Instance))
        {
            root = parent;
        }
        return root.Id;
    }
}

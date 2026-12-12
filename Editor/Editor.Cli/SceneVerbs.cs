using System.Globalization;
using System.Numerics;
using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Undo;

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

    /// <summary>
    /// <c>create &lt;シーン&gt; [&lt;テンプレート&gt;] [--parent &lt;ID&gt;] [--name &lt;名前&gt;] [--position &lt;[x,y,z]&gt;]</c>:
    /// Hierarchy の作成メニューと同じ手順でエンティティを作る。<c>--name</c> はテンプレートの名前の代わりに使う。
    /// </summary>
    public static JsonNode Create(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var key = arguments.Positionals.Count > 1 ? arguments.Positionals[1] : "CreateEmpty";
        var template = EntityTemplates.All.FirstOrDefault(t => t.Key == key)
            ?? throw new CliException($"テンプレートが無い: {key}");
        Vector3? position = arguments.Get("position") is { } positionText ? CliContext.ParseVector3(positionText) : null;
        var (scene, _) = context.LoadScene(source);
        EntityId? parent = arguments.Get("parent") is { } parentText ? CliContext.RequireEntity(scene, parentText) : null;

        var id = EntityId.NewId();
        var components = template.Build(context.Schema);
        if (position is { } value && components.FirstOrDefault(c => c.TypeName == TransformView.TypeName) is { } transform)
        {
            new TransformView(transform).LocalPosition = value;
        }
        new UndoStack().Execute(new CreateEntityCommand(scene, id, parent, arguments.Get("name") ?? template.Name, components));
        context.SaveScene(scene, source);
        return new JsonObject { ["id"] = id.ToString() };
    }

    /// <summary><c>delete &lt;シーン&gt; &lt;ID&gt;…</c>: エンティティを子孫ごと消す。</summary>
    public static JsonNode Delete(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, _) = context.LoadScene(source);
        var ids = RequireEntities(scene, arguments);
        new UndoStack().Execute(DeleteEntitiesCommand.Create(scene, ids));
        return new JsonObject { ["path"] = context.Display(context.SaveScene(scene, source)) };
    }

    /// <summary><c>duplicate &lt;シーン&gt; &lt;ID&gt;…</c>: Hierarchy の複製と同じく子孫ごと複製し、新しい根の ID を返す。</summary>
    public static JsonNode Duplicate(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, _) = context.LoadScene(source);
        var command = DuplicateEntitiesCommand.Create(scene, RequireEntities(scene, arguments));
        new UndoStack().Execute(command);
        context.SaveScene(scene, source);
        return new JsonObject { ["ids"] = new JsonArray([.. command.CopiedRoots.Select(id => (JsonNode)id.ToString())]) };
    }

    /// <summary>
    /// <c>reparent &lt;シーン&gt; &lt;ID&gt; &lt;親の ID か root&gt; [--index &lt;番号&gt;]</c>: 親を変える。
    /// <c>--index</c> は兄弟の中の位置（既定は最後）。自分か自分の子孫を親にするのは <see cref="CliException"/>。
    /// </summary>
    public static JsonNode Reparent(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var index = int.MaxValue;
        if (arguments.Get("index") is { } indexText
            && !int.TryParse(indexText, NumberStyles.None, CultureInfo.InvariantCulture, out index))
        {
            throw new CliException($"--index は 0 以上の整数: {indexText}");
        }
        var (scene, _) = context.LoadScene(source);
        var id = CliContext.RequireEntity(scene, arguments.Positionals[1]);
        EntityId? parent = arguments.Positionals[2] == "root" ? null : CliContext.RequireEntity(scene, arguments.Positionals[2]);
        // ReparentCommand は輪を例外にするだけなので、先に Hierarchy のドロップと同じ判定で操作の失敗にする。
        for (var current = parent; current is { } currentId; current = scene.Find(currentId)!.Parent)
        {
            if (currentId == id)
            {
                throw new CliException($"自分か自分の子孫は親にできない: {arguments.Positionals[2]}");
            }
        }
        new UndoStack().Execute(new ReparentCommand(scene, id, parent, index));
        return new JsonObject { ["path"] = context.Display(context.SaveScene(scene, source)) };
    }

    /// <summary><c>rename &lt;シーン&gt; &lt;ID&gt; &lt;名前&gt;</c>: 名前（EntityInfo の name）を変える。</summary>
    public static JsonNode Rename(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, _) = context.LoadScene(source);
        var id = CliContext.RequireEntity(scene, arguments.Positionals[1]);
        if (scene.Find(id)!.FindComponent(EntityInfoView.TypeName) is null)
        {
            throw new CliException($"{EntityInfoView.TypeName} が無い: {arguments.Positionals[1]}");
        }
        new UndoStack().Execute(SetFieldsCommand.Create(scene, id, EntityInfoView.TypeName, ("name", JsonValue.Create(arguments.Positionals[2]))));
        return new JsonObject { ["path"] = context.Display(context.SaveScene(scene, source)) };
    }

    /// <summary>
    /// <c>add-component &lt;シーン&gt; &lt;ID&gt; &lt;型&gt;</c>: Inspector の Add Component と同じく、型情報の既定値で足す。
    /// 型情報に無い型、Add Component の一覧に無い型（EntityInfo）、すでにある型は <see cref="CliException"/>。
    /// </summary>
    public static JsonNode AddComponent(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, _) = context.LoadScene(source);
        var id = CliContext.RequireEntity(scene, arguments.Positionals[1]);
        var typeName = arguments.Positionals[2];
        if (context.Schema.FindComponent(typeName) is null || typeName == EntityInfoView.TypeName)
        {
            throw new CliException($"足せないコンポーネント: {typeName}");
        }
        if (scene.Find(id)!.FindComponent(typeName) is not null)
        {
            throw new CliException($"すでにある: {typeName}");
        }
        new UndoStack().Execute(new AddComponentCommand(scene, id, context.Schema, typeName));
        return new JsonObject { ["path"] = context.Display(context.SaveScene(scene, source)) };
    }

    /// <summary>
    /// <c>remove-component &lt;シーン&gt; &lt;ID&gt; &lt;型&gt;</c>: Inspector の削除と同じく消す。
    /// Inspector で消せない型（Transform、EntityInfo）と、持っていない型は <see cref="CliException"/>。
    /// </summary>
    public static JsonNode RemoveComponent(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, _) = context.LoadScene(source);
        var id = CliContext.RequireEntity(scene, arguments.Positionals[1]);
        var typeName = arguments.Positionals[2];
        if (typeName is TransformView.TypeName or EntityInfoView.TypeName)
        {
            throw new CliException($"消せないコンポーネント: {typeName}");
        }
        if (scene.Find(id)!.FindComponent(typeName) is null)
        {
            throw new CliException($"{typeName} が無い: {arguments.Positionals[1]}");
        }
        new UndoStack().Execute(new RemoveComponentCommand(scene, id, typeName));
        return new JsonObject { ["path"] = context.Display(context.SaveScene(scene, source)) };
    }

    /// <summary>
    /// <c>set-field &lt;シーン&gt; &lt;ID&gt; &lt;型&gt;.&lt;フィールド&gt;[.&lt;要素&gt;] &lt;値の JSON&gt;</c>: 型情報で検査してから、
    /// Inspector と同じ書き込みの道（連動と Prefab の上書きの記録を含む）で書く（<see cref="FieldWriter"/>）。
    /// </summary>
    public static JsonNode SetField(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, _) = context.LoadScene(source);
        var id = CliContext.RequireEntity(scene, arguments.Positionals[1]);
        new UndoStack().Execute(FieldWriter.Build(scene, id, context.Schema, arguments.Positionals[2], arguments.Positionals[3]));
        return new JsonObject { ["path"] = context.Display(context.SaveScene(scene, source)) };
    }

    // 2 つ目からの位置の引数を、シーンにあるエンティティの ID として読む。
    private static List<EntityId> RequireEntities(SceneDocument scene, CliArguments arguments)
    {
        return [.. arguments.Positionals.Skip(1).Select(text => CliContext.RequireEntity(scene, text))];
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

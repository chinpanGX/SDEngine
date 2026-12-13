using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Undo;

/// <summary>
/// 選んだエンティティを、子孫ごと写す。写したものには新しい GUID を発番し、元のすぐ後ろの兄弟に入れる。
/// 名前は Unity と同じく、同じ兄弟の中で重ならないよう <c>Cube (1)</c>、<c>Cube (2)</c> と番号を付ける（写した根だけ。子孫の名前はそのまま）。
/// コンポーネントのエンティティの参照（<c>{ "entity": "GUID" }</c>）は、写した木の中を指すものを写しへ付け替え、外を指すものはそのまま。
/// 選んだものの中に親子が混ざっていたら、親の分だけ写す。複数を選んだときは Hierarchy の上からの並び順で写し、全体が 1 回の Undo になり、
/// ランタイムへは 1 つの <c>Batch</c> で送る（変更のまとまり）。
/// 写し方（GUID、名前、付け替えたコンポーネント）は最初の <see cref="Do"/> で決めて覚え、Redo は同じ GUID で作り直す。Undo は写したものを消す。
/// </summary>
[EditorCommand("DuplicateEntities")]
public sealed class DuplicateEntitiesCommand : IUndoableCommand
{
    private readonly SceneDocument _document;
    private readonly IReadOnlyList<EntityId> _sources;
    private List<Copy>? _plan;
    private List<EntityId> _copiedRoots = [];

    private DuplicateEntitiesCommand(SceneDocument document, IReadOnlyList<EntityId> sources)
    {
        _document = document;
        _sources = sources;
    }

    public string Name => "Duplicate";

    /// <summary>写した根（写した木の先頭）。<see cref="Do"/> のあとに入る。元の並び順。</summary>
    public IReadOnlyList<EntityId> CopiedRoots => _copiedRoots;

    /// <param name="ids">複製するエンティティ。無いもの、重なり、別の選んだものの子孫は捨てる。</param>
    /// <exception cref="ArgumentException">複製できるエンティティが 1 つも無い。</exception>
    public static DuplicateEntitiesCommand Create(SceneDocument document, IReadOnlyList<EntityId> ids)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(ids);
        var sources = HierarchyOrder.TopLevel(document, ids);
        return sources.Count == 0
            ? throw new ArgumentException("複製できるエンティティが無い", nameof(ids))
            : new DuplicateEntitiesCommand(document, sources);
    }

    /// <exception cref="KeyNotFoundException">元のエンティティが無い。</exception>
    public void Do()
    {
        _plan ??= BuildPlan();
        using var group = _document.BeginChangeGroup();
        foreach (var copy in _plan)
        {
            var index = int.MaxValue;
            if (copy.SourceToFollow is { } source)
            {
                index = SiblingsOf(_document.Find(source)!.Parent).ToList().IndexOf(source) + 1;
            }
            _document.CreateEntity(copy.Id, copy.Parent, index, copy.Components.Select(component => component.Clone()));
        }
        _copiedRoots = [.. _plan.Where(copy => copy.SourceToFollow is not null).Select(copy => copy.Id)];
    }

    public void Undo()
    {
        if (_plan is null)
        {
            throw new InvalidOperationException("Do の前に Undo はできない");
        }
        using var group = _document.BeginChangeGroup();
        foreach (var root in _plan.Where(copy => copy.SourceToFollow is not null).Reverse())
        {
            if (_document.Contains(root.Id))
            {
                _document.DestroyEntity(root.Id);
            }
        }
    }

    private List<Copy> BuildPlan()
    {
        // 元から写しへの ID の対応。参照の付け替えは、全部の写しの ID が決まってから行う。
        var map = new Dictionary<EntityId, EntityId>();
        var order = new List<(EntityData Source, bool IsRoot)>();
        foreach (var source in _sources)
        {
            var root = _document.Find(source) ?? throw new KeyNotFoundException($"エンティティが無い: {source}");
            var pending = new Stack<EntityData>();
            pending.Push(root);
            var isRoot = true;
            while (pending.Count > 0)
            {
                var entity = pending.Pop();
                map[entity.Id] = EntityId.NewId();
                order.Add((entity, isRoot));
                isRoot = false;
                foreach (var child in entity.Children.Reverse())
                {
                    pending.Push(_document.Find(child)!);
                }
            }
        }

        // 名前の重なりは、同じ兄弟の中で、これから足す写しの名前も含めて避ける（根は default のキー）。
        var usedNames = new Dictionary<EntityId, HashSet<string>>();
        var plan = new List<Copy>();
        foreach (var (source, isRoot) in order)
        {
            var components = source.Components.Select(component => RetargetedClone(component, map)).ToList();
            if (!isRoot)
            {
                plan.Add(new Copy(map[source.Id], map[source.Parent!.Value], null, components));
                continue;
            }

            var key = source.Parent ?? default;
            if (!usedNames.TryGetValue(key, out var used))
            {
                used = [.. SiblingsOf(source.Parent).Select(NameOf)];
                usedNames[key] = used;
            }
            var name = UniqueName(NameOf(source.Id), used);
            used.Add(name);
            if (components.Find(component => component.TypeName == EntityInfoView.TypeName) is { } info)
            {
                new EntityInfoView(info).Name = name;
            }
            plan.Add(new Copy(map[source.Id], source.Parent, source.Id, components));
        }
        return plan;
    }

    private IReadOnlyList<EntityId> SiblingsOf(EntityId? parent)
    {
        return parent is { } id ? _document.Find(id)!.Children : _document.Roots;
    }

    private string NameOf(EntityId id)
    {
        return _document.Find(id)!.FindComponent(EntityInfoView.TypeName) is { } info ? new EntityInfoView(info).Name : "";
    }

    /// <summary>
    /// 「名前 (n)」の n を、使われていない最小の 1 以上の数にする。もとの名前の終わりが「 (n)」なら、それを外した名前に番号を付け直す（Unity と同じ）。
    /// </summary>
    internal static string UniqueName(string name, ISet<string> used)
    {
        var baseName = name;
        if (name.EndsWith(')'))
        {
            var open = name.LastIndexOf(" (", StringComparison.Ordinal);
            if (open > 0 && int.TryParse(name.AsSpan(open + 2, name.Length - open - 3), out var existing) && existing >= 0)
            {
                baseName = name[..open];
            }
        }
        for (var number = 1; ; number++)
        {
            var candidate = $"{baseName} ({number})";
            if (!used.Contains(candidate))
            {
                return candidate;
            }
        }
    }

    private static ComponentData RetargetedClone(ComponentData source, Dictionary<EntityId, EntityId> map)
    {
        var clone = source.Clone();
        foreach (var value in clone.Values.Values)
        {
            Retarget(value, map);
        }
        return clone;
    }

    // エンティティの参照（{ "entity": GUID }）が、写した木の中を指すなら、写しの GUID にする。値は複製済みなので、その場で直す。
    private static void Retarget(JsonNode? node, Dictionary<EntityId, EntityId> map)
    {
        switch (node)
        {
            case JsonObject target:
                if (target["entity"] is JsonValue reference && reference.TryGetValue<string>(out var text)
                    && EntityId.TryParse(text, out var id) && map.TryGetValue(id, out var copy))
                {
                    target["entity"] = copy.ToString();
                }
                foreach (var (key, child) in target.ToList())
                {
                    if (key != "entity")
                    {
                        Retarget(child, map);
                    }
                }
                break;
            case JsonArray array:
                foreach (var item in array)
                {
                    Retarget(item, map);
                }
                break;
            default:
                break;
        }
    }

    /// <param name="SourceToFollow">写した根のとき、その元（このすぐ後ろに入れる）。子孫は null（親の末尾に入れる）。</param>
    private sealed record Copy(EntityId Id, EntityId? Parent, EntityId? SourceToFollow, List<ComponentData> Components);
}

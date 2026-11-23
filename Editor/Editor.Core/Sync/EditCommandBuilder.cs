using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// <see cref="SceneDocument.Changed"/>（変更の通知）を受けて、ランタイムへ送る命令の <see cref="Envelope"/> を作り、
/// <see cref="IRuntimeChannel"/> で送る（FR-EDT-03）。
/// 1 回の通知の <see cref="FieldsChanged"/> は 1 つの <c>SetFields</c> にまとめる。1 回の通知に変化が 2 つ以上あるときは、
/// 1 つの <c>Batch</c> にする（Undo 1 回の単位）。
/// つながっていないあいだは送らない（つないだときの全体送りで追いつく。FR-EDT-14）。
/// 通し番号（<c>epoch</c>、<c>seq</c>）は FR-EDT-14 の <c>SyncSession</c> が付ける。
/// </summary>
public sealed class EditCommandBuilder : IDisposable
{
    private readonly SceneDocument _document;
    private readonly IRuntimeChannel _channel;

    public EditCommandBuilder(SceneDocument document, IRuntimeChannel channel)
    {
        _document = document;
        _channel = channel;
        _document.Changed += OnChanged;
    }

    public void Dispose()
    {
        _document.Changed -= OnChanged;
    }

    /// <summary>
    /// 1 回の通知の変化を、送る命令にする。命令にするものが無いとき（<see cref="DocumentReplaced"/> だけのときなど）は null。
    /// 値は、いまのドキュメントから読む（通知は、変更のあとに出る）。
    /// </summary>
    public static Envelope? Build(SceneDocument document, IReadOnlyList<SceneChange> changes)
    {
        var items = new List<(string Type, JsonObject Body)>();
        var inDestroyedRun = false;
        foreach (var change in changes)
        {
            // 子孫の削除も 1 件ずつ通知に入る（親が先）が、DestroyEntity は子孫ごと消すので、先頭の 1 件だけ送る。
            if (change is EntityDestroyed)
            {
                if (inDestroyedRun)
                {
                    continue;
                }
                inDestroyedRun = true;
            }
            else
            {
                inDestroyedRun = false;
            }

            if (ToCommand(document, change) is { } item)
            {
                items.Add(item);
            }
        }

        switch (items.Count)
        {
            case 0:
                return null;
            case 1:
                return new Envelope { Kind = EnvelopeKind.Command, Type = items[0].Type, Body = items[0].Body };
            default:
                var batch = new Batch
                {
                    Commands = [.. items.Select(item => new BatchItem { Type = item.Type, Body = item.Body })],
                };
                return Envelope.Create(EnvelopeKind.Command, Batch.MessageType, batch);
        }
    }

    private void OnChanged(object? sender, SceneChangedEventArgs e)
    {
        // ランタイムがすでに同じ値の変更（ギズモのドラッグ中）は、送り返さない。
        if (e.FromRuntime || !_channel.IsConnected)
        {
            return;
        }
        if (Build(_document, e.Changes) is { } envelope)
        {
            _channel.Send(envelope);
        }
    }

    private static (string Type, JsonObject Body)? ToCommand(SceneDocument document, SceneChange change)
    {
        switch (change)
        {
            case EntityCreated created:
                if (document.Find(created.Id) is not { } entity)
                {
                    return null;
                }
                return (CreateEntity.MessageType, Body(new CreateEntity
                {
                    Guid = created.Id.ToString(),
                    Parent = created.Parent?.ToString() ?? string.Empty,
                    Index = created.Index,
                    Components = ComponentsToJson(entity),
                }));
            case EntityDestroyed destroyed:
                return (DestroyEntity.MessageType, Body(new DestroyEntity { Guid = destroyed.Id.ToString() }));
            case EntityReparented reparented:
                return (Reparent.MessageType, Body(new Reparent
                {
                    Guid = reparented.Id.ToString(),
                    Parent = reparented.NewParent?.ToString() ?? string.Empty,
                    Index = reparented.Index,
                }));
            case ComponentAdded added:
                if (document.Find(added.Id)?.FindComponent(added.TypeName) is not { } addedComponent)
                {
                    return null;
                }
                return (AddComponent.MessageType, Body(new AddComponent
                {
                    Guid = added.Id.ToString(),
                    Component = added.TypeName,
                    Data = ValuesToJson(addedComponent),
                }));
            case ComponentRemoved removed:
                return (RemoveComponent.MessageType, Body(new RemoveComponent
                {
                    Guid = removed.Id.ToString(),
                    Component = removed.TypeName,
                }));
            case FieldsChanged changed:
                if (document.Find(changed.Id)?.FindComponent(changed.TypeName) is not { } component)
                {
                    return null;
                }
                var fields = new JsonObject();
                foreach (var path in changed.Paths)
                {
                    if (TryReadPath(component, path, out var value))
                    {
                        fields[path] = value?.DeepClone();
                    }
                }
                return (SetFields.MessageType, Body(new SetFields
                {
                    Guid = changed.Id.ToString(),
                    Component = changed.TypeName,
                    Fields = fields,
                }));
            default:
                // DocumentReplaced は、全体送り（FR-EDT-14）で運ぶ。
                return null;
        }
    }

    private static JsonObject Body<T>(T message)
        where T : notnull
    {
        return JsonSerializer.SerializeToNode(message, ProtocolJson.Options) as JsonObject
            ?? throw new InvalidOperationException("メッセージが JSON のオブジェクトにならない");
    }

    private static JsonObject ComponentsToJson(EntityData entity)
    {
        var components = new JsonObject();
        foreach (var component in entity.Components)
        {
            components[component.TypeName] = ValuesToJson(component);
        }
        return components;
    }

    private static JsonObject ValuesToJson(ComponentData component)
    {
        var values = new JsonObject();
        foreach (var (name, value) in component.Values)
        {
            values[name] = value?.DeepClone();
        }
        return values;
    }

    /// <summary>
    /// フィールド名か、入れ子の値の道（"localPosition.0"、"localPosition[0]"）の指す値を読む。
    /// <see cref="SceneDocument.SetFields"/> と同じ道の書き方。
    /// </summary>
    internal static bool TryReadPath(ComponentData component, string path, out JsonNode? value)
    {
        value = null;
        var segments = path.Split(['.', '[', ']'], StringSplitOptions.RemoveEmptyEntries);
        if (segments.Length == 0 || !component.Values.TryGetValue(segments[0], out var node))
        {
            return false;
        }
        foreach (var segment in segments.Skip(1))
        {
            switch (node)
            {
                case JsonObject target when target.ContainsKey(segment):
                    node = target[segment];
                    break;
                case JsonArray array when int.TryParse(segment, out var index) && index >= 0 && index < array.Count:
                    node = array[index];
                    break;
                default:
                    return false;
            }
        }
        value = node;
        return true;
    }
}

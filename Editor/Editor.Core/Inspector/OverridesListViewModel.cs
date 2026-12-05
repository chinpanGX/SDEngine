using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Prefab のインスタンスの上書きの一覧（Inspector の Overrides ボタンで開く）。
/// 変えたコンポーネント、足したコンポーネント、消したコンポーネント、足したエンティティを並べ、項目ごとと全部の Apply、Revert を持つ。
/// </summary>
public sealed class OverridesListViewModel : ObservableObject
{
    private readonly SceneDocument _scene;
    private readonly EntityId _entity;
    private readonly PrefabApplyRevert _prefabs;
    private readonly SchemaDocument _schema;
    private IReadOnlyList<OverrideItemViewModel> _items = [];
    private OverrideItemViewModel? _selectedItem;

    /// <param name="scene">開いているシーン。</param>
    /// <param name="entity">インスタンスのエンティティ（どのメンバーでもよい）。</param>
    /// <param name="prefabs">上書きを元の Prefab に書く、捨てる。</param>
    /// <param name="schema">コンポーネントの型情報。</param>
    public OverridesListViewModel(SceneDocument scene, EntityId entity, PrefabApplyRevert prefabs, SchemaDocument schema)
    {
        _scene = scene;
        _entity = entity;
        _prefabs = prefabs;
        _schema = schema;
        ApplyAllCommand = new RelayCommand(() => Run(() => _prefabs.ApplyAll(_entity)));
        RevertAllCommand = new RelayCommand(() => Run(() => _prefabs.RevertAll(_entity)));
        Refresh();
    }

    /// <summary>上書きの項目。上書きが無ければ空。</summary>
    public IReadOnlyList<OverrideItemViewModel> Items
    {
        get => _items;
        private set => SetProperty(ref _items, value);
    }

    /// <summary>選んだ項目。元の値と今の値を並べて出す。</summary>
    public OverrideItemViewModel? SelectedItem
    {
        get => _selectedItem;
        set => SetProperty(ref _selectedItem, value);
    }

    /// <summary>全部の上書きを、元の Prefab に書く。</summary>
    public IRelayCommand ApplyAllCommand { get; }

    /// <summary>全部の上書きを捨てる。</summary>
    public IRelayCommand RevertAllCommand { get; }

    /// <summary>今の上書きで、一覧を作り直す。同じ名前の項目があれば、選択を残す。</summary>
    public void Refresh()
    {
        var selected = SelectedItem?.Label;
        var items = Build();
        Items = items;
        SelectedItem = items.FirstOrDefault(item => item.Label == selected) ?? items.FirstOrDefault();
    }

    private void Run(Func<bool> change)
    {
        _ = change();
        Refresh();
    }

    private List<OverrideItemViewModel> Build()
    {
        var items = new List<OverrideItemViewModel>();
        if (_scene.Find(_entity)?.PrefabLink is not { } link)
        {
            return items;
        }

        var instance = link.Instance;
        var prefab = _prefabs.Load(instance.SourcePrefab);
        foreach (var member in _scene.Entities().Where(entity => ReferenceEquals(entity.PrefabLink?.Instance, instance)).ToList())
        {
            var memberLink = member.PrefabLink!;
            var id = member.Id;
            var name = NameOf(member);
            var source = prefab?.Entities.FirstOrDefault(entity => entity.Id.LowBits() == memberLink.SourceFileId);
            foreach (var schema in _schema.Components)
            {
                var type = schema.TypeName;
                var target = PrefabOverrides.Target(memberLink, type);
                var kind = PrefabOverrides.IsAddedComponent(member, type) ? "Added"
                    : instance.RemovedComponents.Contains(target) ? "Removed"
                    : instance.Modifications.Any(modification => modification.Target == target) ? "Modified"
                    : null;
                if (kind is null)
                {
                    continue;
                }

                var values = kind != "Modified"
                    ? []
                    : schema.Fields
                        .Where(field => PrefabOverrides.IsOverridden(member, type, field.Name))
                        .Select(field => new OverrideValueViewModel(
                            field.Name, Text(source?.FindComponent(type), field.Name), Text(member.FindComponent(type), field.Name)))
                        .ToList();
                items.Add(new OverrideItemViewModel(
                    $"{name} / {type} ({kind})", $"Overrides_Item_{type}", values,
                    () => Run(() => _prefabs.ApplyComponent(id, type)), () => Run(() => _prefabs.RevertComponent(id, type))));
            }

            foreach (var child in member.Children.Select(_scene.Find).OfType<EntityData>().Where(child => PrefabOverrides.IsAddedChild(child, member)))
            {
                var childId = child.Id;
                var childName = NameOf(child);
                items.Add(new OverrideItemViewModel(
                    $"{childName} (Added Entity)", $"Overrides_Item_Entity_{childName}", [],
                    () => Run(() => _prefabs.ApplyAddedEntity(childId)), () => Run(() => _prefabs.RevertAddedEntity(childId))));
            }
        }

        return items;
    }

    private static string NameOf(EntityData entity)
    {
        return entity.FindComponent(EntityInfoView.TypeName) is { } info ? new EntityInfoView(info).Name : string.Empty;
    }

    // 値は、シーンのデータの形（JSON）のまま出す。
    private static string Text(ComponentData? component, string field)
    {
        return component?.Values.GetValueOrDefault(field)?.ToJsonString() ?? string.Empty;
    }
}

/// <summary>上書きの一覧の 1 項目（コンポーネントか、足したエンティティ）。</summary>
/// <param name="label">一覧に出す文字（エンティティの名前、コンポーネントの型、上書きの種類）。</param>
/// <param name="automationId">UI 自動化の ID。</param>
/// <param name="values">変えたプロパティの、元の値と今の値。値の上書きでない項目は空。</param>
/// <param name="apply">この項目を、元の Prefab に書く。</param>
/// <param name="revert">この項目を捨てる。</param>
public sealed class OverrideItemViewModel(
    string label, string automationId, IReadOnlyList<OverrideValueViewModel> values, Action apply, Action revert)
{
    /// <summary>一覧に出す文字。</summary>
    public string Label { get; } = label;

    /// <summary>UI 自動化の ID。</summary>
    public string AutomationId { get; } = automationId;

    /// <summary>変えたプロパティの、元の値と今の値。</summary>
    public IReadOnlyList<OverrideValueViewModel> Values { get; } = values;

    /// <summary>この項目を、元の Prefab に書く。</summary>
    public IRelayCommand ApplyCommand { get; } = new RelayCommand(apply);

    /// <summary>この項目を捨てる。</summary>
    public IRelayCommand RevertCommand { get; } = new RelayCommand(revert);
}

/// <summary>上書きしたプロパティの 1 行。</summary>
/// <param name="Name">プロパティの名前。</param>
/// <param name="Original">元の Prefab の値。</param>
/// <param name="Current">インスタンスの今の値。</param>
public sealed record OverrideValueViewModel(string Name, string Original, string Current);

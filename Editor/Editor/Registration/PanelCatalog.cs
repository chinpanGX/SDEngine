using System.Reflection;
using System.Windows;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Registration;

/// <summary>
/// 登録されたパネル（<see cref="EditorRegistry"/>）と、その画面（<see cref="EditorPanelViewAttribute"/>）の対応。
/// パネルの ContentId から、ViewModel と画面を作る（FR-EDT-04、FR-EDT-11）。
/// </summary>
public sealed class PanelCatalog
{
    private readonly Dictionary<string, (PanelRegistration Panel, Type ViewType)> _byId;

    private PanelCatalog(EditorRegistry registry, Dictionary<string, (PanelRegistration, Type)> byId)
    {
        Registry = registry;
        _byId = byId;
    }

    public EditorRegistry Registry { get; }

    /// <summary>
    /// ViewModel を、引数の無いコンストラクタで作る代わりに、あるものを渡す関数（null を返すと自分で作る）。
    /// ログの受け口につないだ Console のように、パネルを閉じても持ち続けたい ViewModel に使う。
    /// </summary>
    public Func<Type, object?>? ViewModelProvider { get; set; }

    /// <summary>登録されたパネル。ID の順。</summary>
    public IReadOnlyList<PanelRegistration> Panels => Registry.Panels;

    /// <summary>
    /// アセンブリを調べて作る。ID の重なり、ViewModel に対する画面の重なり、画面の無いパネルは
    /// <see cref="InvalidOperationException"/>（プログラムの誤り）。
    /// </summary>
    public static PanelCatalog Scan(IEnumerable<Assembly> assemblies)
    {
        var list = assemblies.ToList();
        var registry = EditorRegistry.Scan(list);

        var views = new Dictionary<Type, Type>();
        foreach (var type in list.SelectMany(assembly => assembly.GetExportedTypes()))
        {
            var attribute = type.GetCustomAttribute<EditorPanelViewAttribute>(inherit: false);
            if (attribute is null)
            {
                continue;
            }
            if (!views.TryAdd(attribute.ViewModelType, type))
            {
                throw new InvalidOperationException(
                    $"同じ ViewModel の画面が重なっている: {attribute.ViewModelType.FullName}（{views[attribute.ViewModelType].FullName}、{type.FullName}）");
            }
        }

        var byId = new Dictionary<string, (PanelRegistration, Type)>(StringComparer.Ordinal);
        foreach (var panel in registry.Panels)
        {
            if (!views.TryGetValue(panel.ViewModelType, out var viewType))
            {
                throw new InvalidOperationException(
                    $"パネルの画面（EditorPanelView）が無い: {panel.Id}（{panel.ViewModelType.FullName}）");
            }
            byId.Add(panel.Id, (panel, viewType));
        }
        return new PanelCatalog(registry, byId);
    }

    public bool Contains(string id)
    {
        return _byId.ContainsKey(id);
    }

    public PanelRegistration Get(string id)
    {
        return _byId[id].Panel;
    }

    public Type GetViewType(string id)
    {
        return _byId[id].ViewType;
    }

    /// <summary>ViewModel を作り、画面の <c>DataContext</c> に入れて返す。UI スレッドで呼ぶ。</summary>
    public FrameworkElement CreateView(string id)
    {
        var (panel, viewType) = _byId[id];
        var viewModel = ViewModelProvider?.Invoke(panel.ViewModelType)
            ?? Activator.CreateInstance(panel.ViewModelType)
            ?? throw new InvalidOperationException($"ViewModel を作れない: {panel.ViewModelType.FullName}");
        var view = (FrameworkElement)(Activator.CreateInstance(viewType)
            ?? throw new InvalidOperationException($"画面を作れない: {viewType.FullName}"));
        view.DataContext = viewModel;
        return view;
    }
}

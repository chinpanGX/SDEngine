using System.Reflection;

namespace SDEngine.Editor.Core.Registration;

/// <summary>登録されたパネル 1 件。</summary>
public sealed record PanelRegistration(string Id, string Title, Type ViewModelType);

/// <summary>登録された CustomEditor 1 件。</summary>
public sealed record CustomEditorRegistration(string ComponentType, Type ViewModelType);

/// <summary>登録された PropertyDrawer 1 件。</summary>
public sealed record PropertyDrawerRegistration(string FieldType, Type ViewModelType);

/// <summary>登録されたコマンド 1 件。</summary>
public sealed record CommandRegistration(string Id, Type CommandType);

/// <summary>
/// 属性（<see cref="EditorPanelAttribute"/>、<see cref="CustomEditorAttribute"/>、<see cref="PropertyDrawerAttribute"/>、<see cref="EditorCommandAttribute"/>）で
/// 自己登録された型の一覧。一覧そのものにはファイルを持たず、アセンブリの型を調べて作る。
/// </summary>
public sealed class EditorRegistry
{
    private EditorRegistry(
        IReadOnlyList<PanelRegistration> panels,
        IReadOnlyList<CustomEditorRegistration> customEditors,
        IReadOnlyList<PropertyDrawerRegistration> propertyDrawers,
        IReadOnlyList<CommandRegistration> commands)
    {
        Panels = panels;
        CustomEditors = customEditors;
        PropertyDrawers = propertyDrawers;
        Commands = commands;
    }

    /// <summary>パネル。ID の順。</summary>
    public IReadOnlyList<PanelRegistration> Panels { get; }

    /// <summary>CustomEditor。コンポーネントの型の名前の順。</summary>
    public IReadOnlyList<CustomEditorRegistration> CustomEditors { get; }

    /// <summary>PropertyDrawer。フィールドの型の名前の順。</summary>
    public IReadOnlyList<PropertyDrawerRegistration> PropertyDrawers { get; }

    /// <summary>コマンド。ID の順。</summary>
    public IReadOnlyList<CommandRegistration> Commands { get; }

    /// <summary>
    /// アセンブリの public な型を調べて一覧を作る。同じ ID が重なったら、ID と型の名前を書いた
    /// <see cref="InvalidOperationException"/> を投げる（プログラムの誤り）。
    /// </summary>
    public static EditorRegistry Scan(IEnumerable<Assembly> assemblies)
    {
        return ScanTypes(assemblies.SelectMany(assembly => assembly.GetExportedTypes()));
    }

    /// <summary>型の並びを調べて一覧を作る。<see cref="Scan"/> の本体。</summary>
    public static EditorRegistry ScanTypes(IEnumerable<Type> types)
    {
        var panels = new List<PanelRegistration>();
        var customEditors = new List<CustomEditorRegistration>();
        var drawers = new List<PropertyDrawerRegistration>();
        var commands = new List<CommandRegistration>();
        foreach (var type in types)
        {
            if (!type.IsClass || type.IsAbstract)
            {
                continue;
            }
            var panel = type.GetCustomAttribute<EditorPanelAttribute>(inherit: false);
            if (panel is not null)
            {
                panels.Add(new PanelRegistration(panel.Id, panel.Title, type));
            }
            foreach (var editor in type.GetCustomAttributes<CustomEditorAttribute>(inherit: false))
            {
                customEditors.Add(new CustomEditorRegistration(editor.ComponentType, type));
            }
            foreach (var drawer in type.GetCustomAttributes<PropertyDrawerAttribute>(inherit: false))
            {
                drawers.Add(new PropertyDrawerRegistration(drawer.FieldType, type));
            }
            var command = type.GetCustomAttribute<EditorCommandAttribute>(inherit: false);
            if (command is not null)
            {
                commands.Add(new CommandRegistration(command.Id, type));
            }
        }

        return new EditorRegistry(
            SortUnique(panels, item => item.Id, item => item.ViewModelType, "パネルの ID"),
            SortUnique(customEditors, item => item.ComponentType, item => item.ViewModelType, "CustomEditor の型の名前"),
            SortUnique(drawers, item => item.FieldType, item => item.ViewModelType, "PropertyDrawer の型の名前"),
            SortUnique(commands, item => item.Id, item => item.CommandType, "コマンドの ID"));
    }

    private static List<T> SortUnique<T>(List<T> items, Func<T, string> key, Func<T, Type> type, string label)
    {
        var sorted = items.OrderBy(key, StringComparer.Ordinal).ToList();
        for (var i = 1; i < sorted.Count; i++)
        {
            if (key(sorted[i]) == key(sorted[i - 1]))
            {
                throw new InvalidOperationException(
                    $"{label}が重なっている: {key(sorted[i])}（{type(sorted[i - 1]).FullName}、{type(sorted[i]).FullName}）");
            }
        }
        return sorted;
    }
}

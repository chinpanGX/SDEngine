using System.Reflection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントの型の名前から、手書きの Inspector（<see cref="ICustomComponentEditor"/>）を選ぶ。
/// 選び方は <see cref="CustomEditorAttribute"/>（FR-EDT-11）の登録で、このアセンブリの型を調べて作る。
/// 手書きの Inspector は、<c>public static bool IsAvailable(ComponentEditContext?)</c> を持てる。偽のときは、手書きの Inspector を使わず、
/// 型情報からの自動表示にする（Volume の Inspector が、Profile の置き場の無い文脈で使えないとき）。
/// </summary>
internal static class CustomEditorFactory
{
    private static readonly Lazy<IReadOnlyDictionary<string, Registered>> Editors = new(Scan);

    /// <summary>手書きの Inspector があればそれを、無ければ（または使えない文脈なら）null（型情報からの自動表示にする）。</summary>
    public static ICustomComponentEditor? TryCreate(string typeName, ComponentData data, ComponentEditContext? context)
    {
        if (!Editors.Value.TryGetValue(typeName, out var editor))
        {
            return null;
        }
        if (editor.IsAvailable is { } isAvailable && !(bool)isAvailable.Invoke(null, [context])!)
        {
            return null;
        }
        return (ICustomComponentEditor)editor.Constructor.Invoke([data, context]);
    }

    private static IReadOnlyDictionary<string, Registered> Scan()
    {
        var registry = EditorRegistry.Scan([typeof(CustomEditorFactory).Assembly]);
        var result = new Dictionary<string, Registered>();
        foreach (var editor in registry.CustomEditors)
        {
            if (!typeof(ICustomComponentEditor).IsAssignableFrom(editor.ViewModelType))
            {
                continue;
            }
            var constructor = editor.ViewModelType.GetConstructor([typeof(ComponentData), typeof(ComponentEditContext)])
                ?? throw new InvalidOperationException(
                    $"{editor.ViewModelType.Name} に (ComponentData, ComponentEditContext) を受け取るコンストラクタが無い");
            var isAvailable = editor.ViewModelType.GetMethod(
                "IsAvailable", BindingFlags.Public | BindingFlags.Static, [typeof(ComponentEditContext)]);
            result[editor.ComponentType] = new Registered(constructor, isAvailable);
        }
        return result;
    }

    private sealed record Registered(ConstructorInfo Constructor, MethodInfo? IsAvailable);
}

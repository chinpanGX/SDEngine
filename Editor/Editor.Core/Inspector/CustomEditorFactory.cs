using System.Reflection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントの型の名前から、手書きの Inspector（<see cref="ICustomComponentEditor"/>）を選ぶ。
/// 選び方は <see cref="CustomEditorAttribute"/>（FR-EDT-11）の登録で、このアセンブリの型を調べて作る。
/// </summary>
internal static class CustomEditorFactory
{
    private static readonly Lazy<IReadOnlyDictionary<string, ConstructorInfo>> Constructors = new(Scan);

    /// <summary>手書きの Inspector があればそれを、無ければ null（型情報からの自動表示にする）。</summary>
    public static ICustomComponentEditor? TryCreate(string typeName, ComponentData data, ComponentEditContext? context)
    {
        return Constructors.Value.TryGetValue(typeName, out var constructor)
            ? (ICustomComponentEditor)constructor.Invoke([data, context])
            : null;
    }

    private static IReadOnlyDictionary<string, ConstructorInfo> Scan()
    {
        var registry = EditorRegistry.Scan([typeof(CustomEditorFactory).Assembly]);
        var result = new Dictionary<string, ConstructorInfo>();
        foreach (var editor in registry.CustomEditors)
        {
            if (!typeof(ICustomComponentEditor).IsAssignableFrom(editor.ViewModelType))
            {
                continue;
            }
            var constructor = editor.ViewModelType.GetConstructor([typeof(ComponentData), typeof(ComponentEditContext)])
                ?? throw new InvalidOperationException(
                    $"{editor.ViewModelType.Name} に (ComponentData, ComponentEditContext) を受け取るコンストラクタが無い");
            result[editor.ComponentType] = constructor;
        }
        return result;
    }
}

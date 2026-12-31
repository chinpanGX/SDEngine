using System.Reflection;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// <c>ftype</c> から、型ごとの部品を選ぶ。選び方は <see cref="PropertyDrawerAttribute"/> の登録で、
/// このアセンブリの部品を調べて作る。部品を持たない <c>ftype</c> は、型によらない <see cref="FieldRowViewModel"/> にする。
/// </summary>
internal static class FieldRowFactory
{
    private static readonly Lazy<IReadOnlyDictionary<string, ConstructorInfo>> Constructors = new(Scan);

    public static FieldRowViewModel Create(FieldViewModel field)
    {
        // 曲線の部品は、くり返しの形を決める引数も取る。登録の表は、項目だけを受け取る部品しか作れない。
        if (field.Schema.FieldType == "curve")
        {
            return new CurveEditorViewModel(field);
        }
        if (Constructors.Value.TryGetValue(field.Schema.FieldType, out var constructor))
        {
            return (FieldRowViewModel)constructor.Invoke([field]);
        }
        return new FieldRowViewModel(field);
    }

    private static IReadOnlyDictionary<string, ConstructorInfo> Scan()
    {
        var registry = EditorRegistry.Scan([typeof(FieldRowFactory).Assembly]);
        var result = new Dictionary<string, ConstructorInfo>();
        foreach (var drawer in registry.PropertyDrawers)
        {
            if (!typeof(FieldRowViewModel).IsAssignableFrom(drawer.ViewModelType))
            {
                continue;
            }
            var constructor = drawer.ViewModelType.GetConstructor([typeof(FieldViewModel)])
                ?? throw new InvalidOperationException($"{drawer.ViewModelType.Name} に FieldViewModel を受け取るコンストラクタが無い");
            result[drawer.FieldType] = constructor;
        }
        return result;
    }
}

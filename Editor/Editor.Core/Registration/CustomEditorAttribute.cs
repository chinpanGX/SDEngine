namespace SDEngine.Editor.Core.Registration;

/// <summary>
/// コンポーネントの表示を作る ViewModel に付ける（Inspector が使う。FR-INS-03）。
/// コンポーネントの C# のクラスは作らないので、型は名前（<c>"Transform"</c> など）で指す（D-ECS-08）。
/// </summary>
[AttributeUsage(AttributeTargets.Class, AllowMultiple = true, Inherited = false)]
public sealed class CustomEditorAttribute : Attribute
{
    public CustomEditorAttribute(string componentType)
    {
        ComponentType = componentType;
    }

    /// <summary>コンポーネントの型の名前（型情報の名前）。</summary>
    public string ComponentType { get; }
}

namespace SDEngine.Editor.Core.Registration;

/// <summary>
/// フィールド 1 行を作る ViewModel に付ける（Inspector が使う）。
/// 型は、型情報の <c>ftype</c>（FR-EDT-02）の名前で指す。
/// </summary>
[AttributeUsage(AttributeTargets.Class, AllowMultiple = true, Inherited = false)]
public sealed class PropertyDrawerAttribute : Attribute
{
    public PropertyDrawerAttribute(string fieldType)
    {
        FieldType = fieldType;
    }

    /// <summary>フィールドの型（<c>ftype</c>）の名前。</summary>
    public string FieldType { get; }
}

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// アセットの GUID（128bit）。表記はハイフンなし小文字 16 進 32 桁。
/// エンティティの GUID（<see cref="Data.EntityId"/>）とは形式が同じで、別々の表で管理するので、型も分ける。
/// </summary>
public readonly record struct AssetGuid(Guid Value)
{
    public static AssetGuid NewId()
    {
        return new AssetGuid(Guid.NewGuid());
    }

    /// <summary>ハイフンなし、小文字の 16 進数 32 桁だけを受ける。</summary>
    public static bool TryParse(string? text, out AssetGuid guid)
    {
        guid = default;
        if (text is not { Length: 32 } || !text.All(c => c is (>= '0' and <= '9') or (>= 'a' and <= 'f')))
        {
            return false;
        }
        guid = new AssetGuid(Guid.ParseExact(text, "N"));
        return true;
    }

    /// <exception cref="FormatException">32 桁の小文字の 16 進数でないとき。</exception>
    public static AssetGuid Parse(string text)
    {
        return TryParse(text, out var guid) ? guid : throw new FormatException($"アセットの GUID の形が違う: {text}");
    }

    public override string ToString()
    {
        return this.Value.ToString("N");
    }
}

namespace SDEngine.Editor.Core.Data;

/// <summary>
/// エディタが発番する 128bit の GUID（U-04）。表記はハイフンなし小文字 16 進 32 桁（02_規約 §3.3）。
/// </summary>
public readonly record struct EntityId(Guid Value)
{
    public static EntityId NewId()
    {
        return new EntityId(Guid.NewGuid());
    }

    /// <summary>ハイフンなし、小文字の 16 進数 32 桁だけを受ける。</summary>
    public static bool TryParse(string? text, out EntityId id)
    {
        id = default;
        if (text is not { Length: 32 } || !text.All(c => c is (>= '0' and <= '9') or (>= 'a' and <= 'f')))
        {
            return false;
        }
        id = new EntityId(Guid.ParseExact(text, "N"));
        return true;
    }

    /// <exception cref="FormatException">32 桁の小文字の 16 進数でないとき。</exception>
    public static EntityId Parse(string text)
    {
        return TryParse(text, out var id) ? id : throw new FormatException($"エンティティ ID の形が違う: {text}");
    }

    /// <summary>文字の表記の順の 16 バイト。.NET の Guid の内部の並び（先頭 3 つがリトルエンディアン）とは違う。</summary>
    public byte[] ToBytes()
    {
        return Convert.FromHexString(this.ToString());
    }

    /// <summary>下位 64 bit（表記の後ろ 16 桁）。GameObject の fileID（D-ENG-59 (B)）。</summary>
    public long LowBits()
    {
        return unchecked((long)Convert.ToUInt64(this.ToString()[16..], 16));
    }

    public override string ToString()
    {
        return this.Value.ToString("N");
    }
}

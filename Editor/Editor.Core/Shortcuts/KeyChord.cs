using System.Diagnostics.CodeAnalysis;
using System.Globalization;

namespace SDEngine.Editor.Core.Shortcuts;

/// <summary>
/// <c>"Ctrl+Z"</c>、<c>"Q"</c> の形のキーの組。<c>Shortcut</c> メッセージの <c>chord</c> と同じ書き方（修飾キーは Ctrl、Shift、Alt の順）。
/// WPF の型に依存しない。読むときは大文字小文字を区別せず、<see cref="Key"/> は先頭だけ大文字にそろえる（<c>f2</c> は <c>F2</c>）。
/// </summary>
public readonly record struct KeyChord(bool Ctrl, bool Shift, bool Alt, string Key)
{
    /// <summary><paramref name="text"/> を読む。空、キーの無い形（<c>"Ctrl+"</c>）、キーが 2 つの形は false。</summary>
    public static bool TryParse([NotNullWhen(true)] string? text, out KeyChord chord)
    {
        chord = default;
        if (string.IsNullOrWhiteSpace(text))
        {
            return false;
        }
        bool ctrl = false, shift = false, alt = false;
        string? key = null;
        foreach (var part in text.Split('+', StringSplitOptions.TrimEntries))
        {
            if (part.Length == 0 || key is not null)
            {
                return false;
            }
            switch (part.ToLowerInvariant())
            {
                case "ctrl" or "control":
                    ctrl = true;
                    break;
                case "shift":
                    shift = true;
                    break;
                case "alt":
                    alt = true;
                    break;
                default:
                    key = char.ToUpper(part[0], CultureInfo.InvariantCulture) + part[1..].ToLowerInvariant();
                    break;
            }
        }
        if (key is null)
        {
            return false;
        }
        chord = new KeyChord(ctrl, shift, alt, key);
        return true;
    }

    /// <exception cref="FormatException"><paramref name="text"/> が読めないとき。</exception>
    public static KeyChord Parse(string text)
    {
        return TryParse(text, out var chord) ? chord : throw new FormatException($"キーの組を読めない: \"{text}\"");
    }

    /// <summary>Ctrl か Alt を伴うか。伴わないキー（Q、F、Delete など）は、文字の入力と区別が付かない。</summary>
    public bool HasCommandModifier => Ctrl || Alt;

    public override string ToString()
    {
        return (Ctrl ? "Ctrl+" : string.Empty) + (Shift ? "Shift+" : string.Empty) + (Alt ? "Alt+" : string.Empty) + Key;
    }
}

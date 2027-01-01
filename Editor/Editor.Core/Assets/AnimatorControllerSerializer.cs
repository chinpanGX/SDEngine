namespace SDEngine.Editor.Core.Assets;

/// <summary>Animator Controller のファイル（YAML）が読めない。</summary>
public sealed class AnimatorControllerException : Exception
{
    public AnimatorControllerException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// Animator Controller（<c>.controller</c>）の YAML の読み書き。形は Unity が書くものに、状態の <c>m_Loop</c> を足したもの。
/// ランタイム側の LoadAnimatorController（Asset）が同じファイルを読む。読める値と読めない値の決まりは、C++ と同じにする
/// （違うと、エディタの表示と Runtime の動きが違うため）。知らない項目とドキュメントは、往復で残す。
/// </summary>
public static class AnimatorControllerSerializer
{
    /// <summary>参照と <c>.meta</c> が指す、ファイルの中の番号。</summary>
    public const long ControllerFileId = 9100000;

    internal const int ControllerClassId = 91;
    internal const int BlendTreeClassId = 206;
    internal const int StateTransitionClassId = 1101;
    internal const int StateClassId = 1102;
    internal const int StateMachineClassId = 1107;
    internal const int EntryTransitionClassId = 1109;

    /// <exception cref="AnimatorControllerException">ファイルの形が違う、値が読めないとき。</exception>
    public static AnimatorControllerDocument ReadFile(string path)
    {
        return Read(File.ReadAllText(path), path);
    }

    /// <exception cref="AnimatorControllerException">ファイルの形が違う、値が読めないとき。</exception>
    public static AnimatorControllerDocument Read(string yaml, string? path = null)
    {
        return AnimatorControllerReader.Read(yaml, path);
    }

    public static string Write(AnimatorControllerDocument document)
    {
        return AnimatorControllerWriter.Write(document);
    }
}

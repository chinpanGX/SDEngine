using System.Text.RegularExpressions;
using Xunit;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// UI テストが本物の入力（マウス、キーボード、フォーカス）を使わないことの見張り（D-PH-31）。
/// 利用者の入力を奪うため、イベント（UI Automation のパターン）か PostMessage/SendMessage で書く。
/// どうしても本物の入力が要る行だけ、同じ行に `// 本物の入力: <理由>` の注を付ける。
/// </summary>
public class NoRealInputGuardTests
{
    private static readonly Regex Forbidden = new(
        @"\b(Mouse|Keyboard)\s*\.|\.\s*(Click|DoubleClick|RightClick|Focus|SetForeground|DragTo|WaitUntilClickable)\s*\(|\bSendInput\b|\bSetForegroundWindow\b|\bSetFocus\b",
        RegexOptions.Compiled);

    [Fact]
    public void UiTestsDoNotUseRealInput()
    {
        var root = UiTestsDirectory();
        var self = nameof(NoRealInputGuardTests) + ".cs";
        var violations = new List<string>();
        foreach (var file in Directory.EnumerateFiles(root, "*.cs", SearchOption.AllDirectories))
        {
            if (file.Contains($"{Path.DirectorySeparatorChar}obj{Path.DirectorySeparatorChar}")
                || file.Contains($"{Path.DirectorySeparatorChar}bin{Path.DirectorySeparatorChar}")
                || Path.GetFileName(file) == self)
            {
                continue;
            }
            var lines = File.ReadAllLines(file);
            for (var i = 0; i < lines.Length; i++)
            {
                if (Forbidden.IsMatch(lines[i]) && !lines[i].Contains("// 本物の入力:", StringComparison.Ordinal))
                {
                    violations.Add($"{Path.GetRelativePath(root, file)}:{i + 1}: {lines[i].Trim()}");
                }
            }
        }

        Assert.True(violations.Count == 0, "本物の入力を使っている:\n" + string.Join("\n", violations));
    }

    private static string UiTestsDirectory()
    {
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory != null; directory = directory.Parent)
        {
            if (File.Exists(Path.Combine(directory.FullName, "SDEngine.slnx")))
            {
                return Path.Combine(directory.FullName, "Tests", "Editor.UiTests");
            }
        }
        throw new InvalidOperationException("リポジトリの直下（SDEngine.slnx）が見つからない");
    }
}

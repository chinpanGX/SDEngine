using System.Reflection;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Undo.CommandInputs;
using Xunit;
using Xunit.Abstractions;

namespace SDEngine.Editor.Tests.Undo;

/// <summary>登録したコマンドの型をすべて、実行→Undo→Redo して、編集の状態が元に戻るかを確かめる。</summary>
public sealed class CommandRoundTripTests(ITestOutputHelper output)
{
    [Fact]
    public void EveryRegisteredCommand_UndoRestoresTheStateBefore_AndRedoTheStateAfter()
    {
        var registrations = Registrations();
        var inputs = Inputs();
        Assert.Empty(MissingInputs(registrations, inputs));

        foreach (var registration in registrations)
        {
            using var testCase = inputs[registration.Id].Create();
            var before = testCase.Digest();
            var command = testCase.Run();
            Assert.Equal(registration.CommandType, command.GetType());
            var after = testCase.Digest();
            // 状態が変わらない入力では、Undo の確かめにならない。
            Assert.True(before != after, $"{registration.Id}: 実行しても状態が変わらない");

            command.Undo();
            Assert.True(testCase.Digest() == before, $"{registration.Id}: Undo で実行の前に戻らない");
            command.Do();
            Assert.True(testCase.Digest() == after, $"{registration.Id}: Redo で実行の後に戻らない");
        }

        output.WriteLine($"確かめたコマンドの型: {registrations.Count} 個");
        foreach (var registration in registrations)
        {
            output.WriteLine($"  {registration.Id}: {registration.CommandType.FullName}");
        }
    }

    [Fact]
    public void ATypeWithoutInput_IsReportedByName()
    {
        var registrations = new[] { new CommandRegistration("NoInput", typeof(object)), new CommandRegistration("HasInput", typeof(string)) };
        var inputs = new Dictionary<string, ICommandInput> { ["HasInput"] = null! };

        Assert.Equal(["NoInput (System.Object)"], MissingInputs(registrations, inputs));
    }

    [Fact]
    public void EveryCommandClassOfTheEditor_IsRegistered()
    {
        var registered = Registrations().Select(registration => registration.CommandType).ToHashSet();
        var unregistered = typeof(UndoStack).Assembly.GetTypes()
            .Where(type => type is { IsClass: true, IsAbstract: false } && typeof(IUndoableCommand).IsAssignableFrom(type))
            .Where(type => !registered.Contains(type))
            .Select(type => type.FullName)
            .ToList();

        Assert.Empty(unregistered);
    }

    /// <summary>
    /// エディタのコマンドは、外から見えない入れ子の型も含めて登録を集める（<see cref="EditorRegistry.Scan"/> は公開の型だけを見る）。
    /// テストのアセンブリは、ID の重なりを確かめる非公開の型を持つので、公開の型だけを見る。
    /// </summary>
    internal static IReadOnlyList<CommandRegistration> Registrations()
    {
        var editor = EditorRegistry.ScanTypes(typeof(UndoStack).Assembly.GetTypes()).Commands;
        var tests = EditorRegistry.Scan([typeof(CommandRoundTripTests).Assembly]).Commands;
        return [.. editor.Concat(tests).OrderBy(registration => registration.Id, StringComparer.Ordinal)];
    }

    internal static Dictionary<string, ICommandInput> Inputs()
    {
        var inputs = new Dictionary<string, ICommandInput>();
        foreach (var type in typeof(CommandRoundTripTests).Assembly.GetTypes())
        {
            var attribute = type.GetCustomAttribute<CommandInputAttribute>(inherit: false);
            if (attribute is not null)
            {
                inputs.Add(attribute.CommandId, (ICommandInput)Activator.CreateInstance(type, nonPublic: true)!);
            }
        }
        return inputs;
    }

    /// <summary>テストの入力が無いコマンドの型（「ID (型の名前)」）。1 つでもあれば、確かめの抜けとして失敗にする。</summary>
    internal static IReadOnlyList<string> MissingInputs(
        IEnumerable<CommandRegistration> registrations, IReadOnlyDictionary<string, ICommandInput> inputs)
    {
        return [.. registrations
            .Where(registration => !inputs.ContainsKey(registration.Id))
            .Select(registration => $"{registration.Id} ({registration.CommandType.FullName})")];
    }
}

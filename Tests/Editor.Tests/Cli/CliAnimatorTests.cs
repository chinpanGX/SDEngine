using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// animator（Animator Controller の編集）。
public sealed class CliAnimatorTests : IDisposable
{
    private const string ActualPath = "Assets/Actual.controller";
    private const string ExpectedPath = "Assets/Expected.controller";
    private const string EmptyPath = "Assets/Walk.controller";
    private const string SamplePath = "Assets/Scenes/Walk.controller";

    private const string FullJson = """
        {
          "parameters": [
            {"name": "Speed", "type": "Float", "default": 0.5},
            {"name": "Count", "type": "Int", "default": 2},
            {"name": "Grounded", "type": "Bool", "default": true},
            {"name": "Jump", "type": "Trigger", "default": false}
          ],
          "defaultState": "Walk Fast",
          "states": [
            {
              "name": "Idle", "motion": "Assets/Motions/Idle/idle_loop.vrma", "speed": 1, "speedParameter": null,
              "loop": true, "x": 300, "y": 0,
              "transitions": [
                {
                  "index": 0, "destination": "Walk Fast", "exit": false, "hasExitTime": false, "exitTime": 0.5,
                  "fixedDuration": false, "duration": 0.4, "offset": 0.25, "interruptionSource": "CurrentStateThenNextState",
                  "orderedInterruption": false, "canTransitionToSelf": true,
                  "conditions": [
                    {"index": 0, "parameter": "Speed", "mode": "Greater", "threshold": 0.1},
                    {"index": 1, "parameter": "Count", "mode": "NotEqual", "threshold": 3}
                  ]
                }
              ]
            },
            {
              "name": "Walk Fast", "motion": "Assets/Motions/Walk/walk_normal_002.vrma", "speed": -1.5, "speedParameter": "Speed",
              "loop": false, "x": 300, "y": 100,
              "transitions": [
                {
                  "index": 0, "destination": null, "exit": true, "hasExitTime": true, "exitTime": 0.75,
                  "fixedDuration": true, "duration": 0.25, "offset": 0, "interruptionSource": "None",
                  "orderedInterruption": true, "canTransitionToSelf": true, "conditions": []
                }
              ]
            },
            {
              "name": "Empty", "motion": null, "speed": 1, "speedParameter": null,
              "loop": true, "x": 300, "y": 200, "transitions": []
            }
          ],
          "anyStateTransitions": [
            {
              "index": 0, "destination": "Empty", "exit": false, "hasExitTime": false, "exitTime": 0.75,
              "fixedDuration": true, "duration": 0.25, "offset": 0, "interruptionSource": "None",
              "orderedInterruption": true, "canTransitionToSelf": false,
              "conditions": [{"index": 0, "parameter": "Jump", "mode": "If", "threshold": 0}]
            }
          ],
          "entryTransitions": [
            {
              "index": 0, "destination": "Walk Fast",
              "conditions": [{"index": 0, "parameter": "Count", "mode": "Equals", "threshold": 3}]
            }
          ]
        }
        """;

    private static readonly Dictionary<string, string> s_summaries = new()
    {
        ["create"] = "Create an empty Animator Controller (.controller) with its .meta in a folder",
        ["list"] = "List the parameters, the states, the transitions and the conditions of an Animator Controller",
        ["add-parameter"] = "Add a parameter at the end. type: Float, Int, Bool or Trigger",
        ["remove-parameter"] = "Remove a parameter. Fails if a condition or a state speed uses it",
        ["set-parameter"] = "Set the default value of a parameter: a number for Float and Int, true or false for Bool and Trigger",
        ["add-state"] = "Add a state at the end. The first state becomes the default state",
        ["remove-state"] = "Remove a state and all transitions from it and to it",
        ["set-state"] = "Set a field of a state. field: name, motion (path of a .vrma asset), speed, speedParameter (a Float parameter), loop, x or y. An empty value clears motion and speedParameter",
        ["set-default-state"] = "Set the default state",
        ["add-transition"] = "Add a transition at the end of its owner. Give one owner (--from, --any or --entry) and one target (--destination or --exit). Entry cannot go to Exit",
        ["remove-transition"] = "Remove a transition. index: 0-based index in its owner. Give one owner (--from, --any or --entry)",
        ["set-transition"] = "Set a field of a transition. index: 0-based index in its owner. Give one owner (--from, --any or --entry). field: destination (state name, or empty for Exit), hasExitTime, exitTime, fixedDuration, duration, offset, interruptionSource (None, CurrentState, NextState, CurrentStateThenNextState or NextStateThenCurrentState), orderedInterruption or canTransitionToSelf (--any only). With --entry, only destination, and not Exit",
        ["add-condition"] = "Add a condition at the end of a transition. index: 0-based index of the transition in its owner. Give one owner (--from, --any or --entry). mode: Greater or Less for Float; Greater, Less, Equals or NotEqual for Int; If or IfNot for Bool; If for Trigger",
        ["remove-condition"] = "Remove a condition from a transition. index: 0-based index of the transition in its owner. condition: 0-based index of the condition. Give one owner (--from, --any or --entry)",
    };

    private static readonly Dictionary<string, (string? Value, string Summary)> s_options = new()
    {
        ["default"] = ("<value>", "Default value of the new parameter: a number for Float and Int, true or false for Bool and Trigger. Default: 0 or false"),
        ["motion"] = ("<path>", "Motion of the new state (path of a .vrma asset)"),
        ["x"] = ("<number>", "X position of the new state in the graph. Default: 300"),
        ["y"] = ("<number>", "Y position of the new state in the graph. Default: 100 times the number of states"),
        ["from"] = ("<state>", "Name of the state that owns the transition"),
        ["any"] = (null, "Any State owns the transition"),
        ["entry"] = (null, "Entry owns the transition"),
        ["destination"] = ("<state>", "Name of the state the transition goes to"),
        ["exit"] = (null, "The transition goes to Exit"),
        ["threshold"] = ("<number>", "Threshold of the condition. Default: 0"),
    };

    // --name は、作る対象の名前として前からあるので、足したオプションに数えない。
    private static readonly string[] s_optionsBefore = ["name"];

    private readonly CliTestHost _host = new();

    public CliAnimatorTests()
    {
        var text = AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full());
        File.WriteAllText(_host.PathOf(ActualPath), text);
        File.WriteAllText(_host.PathOf(ExpectedPath), text);
        foreach (var motion in new[] { "Assets/Motions/Idle/idle_loop.vrma", "Assets/Motions/Walk/walk_normal_002.vrma" })
        {
            Directory.CreateDirectory(Path.GetDirectoryName(_host.PathOf(motion))!);
            foreach (var path in new[] { motion, motion + ".meta" })
            {
                File.Copy(Path.Combine(DemoRoot, path), _host.PathOf(path));
            }
        }
    }

    public static TheoryData<string> EditNames => [.. AnimatorEditCases.All.Keys];

    private static string DemoRoot => Path.Combine(RepoFile.Root, "Samples", "Demo");

    public void Dispose()
    {
        _host.Dispose();
    }

    [Fact]
    public void List_ReturnsEveryField()
    {
        Assert.Equal(JsonNode.Parse(FullJson)!.ToJsonString(), List(ActualPath));

        Run("animator", "create", "Assets", "--name", "Walk");
        Assert.Equal("""{"parameters":[],"defaultState":null,"states":[],"anyStateTransitions":[],"entryTransitions":[]}""", List(EmptyPath));
    }

    // 指す先の無いものを含むファイルも、直せるように一覧に出す。
    [Fact]
    public void List_ShowsDanglingReferences()
    {
        const string missingGuid = "0123456789abcdef0123456789abcdef";
        var full = AnimatorControllerSamples.Full().Data;
        var idle = full.States[0];
        var data = full with
        {
            States =
            [
                idle with
                {
                    Motion = new AnimatorMotionReference(0, missingGuid, 3),
                    Transitions = [idle.Transitions[0] with { Destination = 999 }],
                },
                full.States[1] with { Motion = new AnimatorMotionReference(777, string.Empty, 0) },
            ],
            EntryTransitions = [full.EntryTransitions[0] with { Destination = 999 }],
            DefaultState = 999,
        };
        File.WriteAllText(_host.PathOf(ActualPath), AnimatorControllerSerializer.Write(new AnimatorControllerDocument(ActualPath, data, 401)));

        var result = _host.Run("animator", "list", ActualPath);

        Assert.Equal(0, result.ExitCode);
        Assert.Contains(missingGuid, Assert.Single(result.Error.Split('\n', StringSplitOptions.RemoveEmptyEntries)), StringComparison.Ordinal);
        var json = JsonNode.Parse(result.Output)!;
        Assert.Equal(missingGuid, (string?)json["states"]![0]!["motion"]);
        Assert.Equal("BlendTree", (string?)json["states"]![1]!["motion"]);
        Assert.Null(json["defaultState"]);
        var transition = json["states"]![0]!["transitions"]![0]!;
        Assert.Null(transition["destination"]);
        Assert.False((bool)transition["exit"]!);
        Assert.Null(json["entryTransitions"]![0]!["destination"]);
    }

    [Theory]
    [MemberData(nameof(EditNames))]
    public void EachVerb_MatchesTheEditorCommand(string name)
    {
        var edit = AnimatorEditCases.All[name];
        var document = AnimatorControllerSerializer.ReadFile(_host.PathOf(ExpectedPath));
        AnimatorControllerCommands.Set(document, name, edit.Edit).Do();
        document.Save();

        var output = Run(["animator", edit.Arguments[0], ActualPath, .. edit.Arguments[1..]]);

        Assert.Equal(List(ExpectedPath), List(ActualPath));
        Assert.Equal(List(ExpectedPath), output.ToJsonString());
    }

    [Fact]
    public void AddTransition_MatchesTheEditorCommand()
    {
        Run("animator", "add-transition", ActualPath, "--from", "Idle", "--destination", "Empty");
        Run("animator", "add-transition", ActualPath, "--any", "--destination", "Idle");
        var document = Read(ActualPath);
        var added = document.Data.States[0].Transitions[^1];
        Assert.Equal(103, added.Destination);
        Assert.Equal((true, 0.75f, true, 0.25f, 0f), (added.HasExitTime, added.ExitTime, added.HasFixedDuration, added.Duration, added.Offset));
        Assert.Equal((TransitionInterruptionSource.None, true), (added.InterruptionSource, added.OrderedInterruption));
        Assert.False(document.Data.AnyStateTransitions[^1].HasExitTime);
        Assert.True(document.Data.AnyStateTransitions[^1].CanTransitionToSelf);
    }

    // list の JSON はパスだけなので、参照の形はファイルを読んで見る。
    [Fact]
    public void Motion_IsWrittenAsAVrmaReference()
    {
        Run("animator", "add-state", ActualPath, "New", "--motion", "Assets/Motions/Idle/idle_loop.vrma");
        Run("animator", "set-state", ActualPath, "Empty", "motion", "Assets/Motions/Walk/walk_normal_002.vrma");
        var data = Read(ActualPath).Data;
        Assert.Equal(new AnimatorMotionReference(0, "68bb6de3db5149dc809d45131de36360", 3), AnimatorControllerEdit.FindState(data, "New").Motion);
        Assert.Equal(new AnimatorMotionReference(0, "05bb7af621cc49039321ec4a90086952", 3), AnimatorControllerEdit.FindState(data, "Empty").Motion);
    }

    [Fact]
    public void Motion_MustBeAVrmaAsset()
    {
        var before = File.ReadAllBytes(_host.PathOf(ActualPath));
        var result = _host.Run("animator", "add-state", ActualPath, "New", "--motion", ExpectedPath);
        Assert.Equal(1, result.ExitCode);
        Assert.Contains(".vrma", result.Error, StringComparison.Ordinal);
        Assert.Equal(before, File.ReadAllBytes(_host.PathOf(ActualPath)));
    }

    [Fact]
    public void Out_LeavesTheSourceUnchanged()
    {
        const string outPath = "Assets/Out.controller";
        var before = File.ReadAllBytes(_host.PathOf(ActualPath));
        Run("animator", "set-default-state", ActualPath, "Empty", "--out", outPath);
        Assert.Equal(before, File.ReadAllBytes(_host.PathOf(ActualPath)));
        Assert.Equal(103, Read(outPath).Data.DefaultState);
    }

    [Fact]
    public void Create_WritesAnEmptyController()
    {
        var created = Run("animator", "create", "Assets", "--name", "Walk");
        Assert.Equal(EmptyPath, (string?)created["path"]);
        Assert.Contains((string)created["guid"]!, File.ReadAllText(_host.PathOf(EmptyPath + ".meta")), StringComparison.Ordinal);
        Assert.Empty(Read(EmptyPath).Data.States);
    }

    [Fact]
    public void FirstState_BecomesTheDefault()
    {
        Run("animator", "create", "Assets", "--name", "Walk");
        Run("animator", "add-state", EmptyPath, "First");
        var output = Run("animator", "add-state", EmptyPath, "Second");
        Assert.Equal("First", (string?)output["defaultState"]);
    }

    [Fact]
    public void RemoveState_RemovesTransitionsToIt()
    {
        Run("animator", "remove-state", ActualPath, "Walk Fast");
        var data = Read(ActualPath).Data;
        Assert.Empty(data.States[0].Transitions);
        Assert.Empty(data.EntryTransitions);
        Assert.Equal(203, Assert.Single(data.AnyStateTransitions).FileId);
        Assert.Equal(101, data.DefaultState);
        var text = File.ReadAllText(_host.PathOf(ActualPath));
        foreach (var id in new[] { 102, 201, 202, 301 })
        {
            Assert.DoesNotContain($"&{id}\n", text, StringComparison.Ordinal);
        }
    }

    [Fact]
    public void RemoveUsedParameter_IsRefusedWithPlaces()
    {
        var before = File.ReadAllBytes(_host.PathOf(ActualPath));
        var result = _host.Run("animator", "remove-parameter", ActualPath, "Speed");
        Assert.Equal(1, result.ExitCode);
        Assert.Equal("パラメータ Speed は使われている: Idle の遷移 0 の条件 0、Walk Fast の Speed\n", result.Error);
        Assert.Equal(before, File.ReadAllBytes(_host.PathOf(ActualPath)));

        Run("animator", "remove-parameter", ActualPath, "Grounded");
        Assert.DoesNotContain(Read(ActualPath).Data.Parameters, parameter => parameter.Name == "Grounded");
    }

    [Theory]
    [InlineData("--destination", "Empty")]
    [InlineData("--from", "Idle", "--any", "--destination", "Empty")]
    [InlineData("--any", "--entry", "--destination", "Empty")]
    [InlineData("--from", "Idle")]
    [InlineData("--from", "Idle", "--destination", "Empty", "--exit")]
    public void Owner_MustBeExactlyOne(params string[] options)
    {
        var before = File.ReadAllBytes(_host.PathOf(ActualPath));
        Assert.Equal(2, _host.Run(["animator", "add-transition", ActualPath, .. options]).ExitCode);
        Assert.Equal(before, File.ReadAllBytes(_host.PathOf(ActualPath)));
    }

    [Fact]
    public void EditedFile_KeepsUnknownContent()
    {
        var text = RepoFile.Read(Path.Combine("Tests", "Data", "AnimatorController", "unity_sample.controller"));
        File.WriteAllText(_host.PathOf(ActualPath), text);
        Run("animator", "add-parameter", ActualPath, "New", "Trigger");
        var after = File.ReadAllText(_host.PathOf(ActualPath));
        Assert.Contains("m_Name: New", after, StringComparison.Ordinal);
        Assert.Contains("\nBlendTree:\n", after, StringComparison.Ordinal);
        Assert.Equal(CycleOffsets(text), CycleOffsets(after));
        Assert.NotEmpty(CycleOffsets(after));

        static string[] CycleOffsets(string yaml) => [.. yaml.Split('\n').Where(line => line.Contains("m_CycleOffset:", StringComparison.Ordinal))];
    }

    [Fact]
    public void OnlyTheCli_CanBuildTheSample()
    {
        CopyDemoAssets();
        var expected = List(SamplePath);
        File.Delete(_host.PathOf(SamplePath));
        File.Delete(_host.PathOf(SamplePath + ".meta"));

        Assert.Equal(SamplePath, (string?)Run("animator", "create", "Assets/Scenes", "--name", "Walk")["path"]);
        Run("animator", "add-parameter", SamplePath, "Walk", "Bool");
        Run("animator", "add-state", SamplePath, "Idle", "--motion", "Assets/Motions/Idle/idle_loop.vrma");
        Run("animator", "add-state", SamplePath, "Walk", "--motion", "Assets/Motions/Walk/walk_normal_002.vrma");
        Run("animator", "add-transition", SamplePath, "--from", "Idle", "--destination", "Walk");
        Run("animator", "set-transition", SamplePath, "0", "hasExitTime", "false", "--from", "Idle");
        Run("animator", "add-condition", SamplePath, "0", "Walk", "If", "--from", "Idle");
        Run("animator", "add-transition", SamplePath, "--from", "Walk", "--destination", "Idle");
        Run("animator", "set-transition", SamplePath, "0", "hasExitTime", "false", "--from", "Walk");
        Run("animator", "add-condition", SamplePath, "0", "Walk", "IfNot", "--from", "Walk");

        Assert.Equal(expected, List(SamplePath));
    }

    [Fact]
    public void SampleScene_HasNoErrors()
    {
        CopyDemoAssets();
        var json = Run("validate", "Assets/Scenes/Walk.scene");
        Assert.True((bool)json["ok"]!, json.ToJsonString());
    }

    [Fact]
    public void HelpJson_ExplainsTheAnimatorOptions()
    {
        var commands = Run("help", "--json")["commands"]!.AsArray().Select(command => command!.AsObject()).ToList();
        var animator = commands.Where(command => (string?)command["group"] == "animator").ToList();
        Assert.Equal(s_summaries, animator.ToDictionary(command => (string)command["verb"]!, command => (string)command["summary"]!));

        var options = animator.SelectMany(command => command["options"]!.AsArray())
            .Select(option => (Name: (string)option!["name"]!, Value: (string?)option["value"], Summary: (string)option["summary"]!))
            .Distinct()
            .Where(option => !s_optionsBefore.Contains(option.Name))
            .ToDictionary(option => option.Name, option => (option.Value, option.Summary));
        Assert.Equal(s_options, options);

        var apply = commands.Single(command => (string?)command["group"] == "prefab" && (string?)command["verb"] == "apply");
        var to = apply["options"]!.AsArray().Single(option => (string?)option!["name"] == "to")!;
        Assert.Equal("<prefab>", (string?)to["value"]);
        Assert.Equal("Prefab to apply to (a variant or its base)", (string?)to["summary"]);
    }

    [Theory]
    [InlineData("remove-parameter", "None")]
    [InlineData("add-parameter", "Speed", "Int")]
    [InlineData("add-parameter", "New", "Double")]
    [InlineData("add-state", "Idle")]
    [InlineData("remove-state", "None")]
    [InlineData("add-parameter", "New", "1")]
    [InlineData("add-parameter", "New", "Float", "--default", "NaN")]
    [InlineData("add-parameter", "New", "Bool", "--default", "2")]
    [InlineData("set-parameter", "Speed", "abc")]
    [InlineData("set-parameter", "Count", "1.5")]
    [InlineData("set-parameter", "Grounded", "yes")]
    [InlineData("set-parameter", "Jump", "2")]
    [InlineData("add-state", "")]
    [InlineData("add-state", "New", "--x", "Infinity")]
    [InlineData("set-state", "Idle", "name", "")]
    [InlineData("set-state", "Idle", "name", "Empty")]
    [InlineData("set-state", "Idle", "speedParameter", "Grounded")]
    [InlineData("set-state", "Idle", "speed", "abc")]
    [InlineData("set-state", "Idle", "motion", "Assets/None.vrma")]
    [InlineData("set-default-state", "None")]
    [InlineData("add-transition", "--from", "Idle", "--destination", "None")]
    [InlineData("add-transition", "--entry", "--exit")]
    [InlineData("set-transition", "0", "destination", "None", "--from", "Idle")]
    [InlineData("set-transition", "0", "destination", "", "--entry")]
    [InlineData("remove-transition", "9", "--from", "Idle")]
    [InlineData("set-transition", "0", "duration", "-1", "--from", "Idle")]
    [InlineData("set-transition", "0", "canTransitionToSelf", "false", "--from", "Idle")]
    [InlineData("set-transition", "0", "interruptionSource", "9", "--from", "Idle")]
    [InlineData("add-condition", "0", "Speed", "Greater", "--from", "Idle", "--threshold", "NaN")]
    [InlineData("add-condition", "0", "Speed", "Equals", "--from", "Idle")]
    [InlineData("add-condition", "0", "Grounded", "Greater", "--from", "Idle")]
    [InlineData("add-condition", "0", "Jump", "IfNot", "--from", "Idle")]
    [InlineData("remove-condition", "0", "9", "--from", "Idle")]
    public void InvalidInput_FailsWithoutWriting(string verb, params string[] rest)
    {
        var before = File.ReadAllBytes(_host.PathOf(ActualPath));
        var result = _host.Run(["animator", verb, ActualPath, .. rest]);
        Assert.Equal(1, result.ExitCode);
        Assert.NotEmpty(result.Error);
        Assert.Equal(before, File.ReadAllBytes(_host.PathOf(ActualPath)));
    }

    private JsonNode Run(params string[] args)
    {
        var result = _host.Run(args);
        Assert.True(result.ExitCode == 0, result.Error);
        return JsonNode.Parse(result.Output)!;
    }

    private string List(string path)
    {
        return Run("animator", "list", path).ToJsonString();
    }

    private AnimatorControllerDocument Read(string path)
    {
        return AnimatorControllerSerializer.ReadFile(_host.PathOf(path));
    }

    private void CopyDemoAssets()
    {
        var source = Path.Combine(DemoRoot, "Assets");
        foreach (var file in Directory.EnumerateFiles(source, "*", SearchOption.AllDirectories))
        {
            var target = Path.Combine(_host.Root, "Assets", Path.GetRelativePath(source, file));
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            File.Copy(file, target, overwrite: true);
        }
    }
}

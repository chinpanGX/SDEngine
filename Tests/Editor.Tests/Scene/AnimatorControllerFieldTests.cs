using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using Xunit;

namespace SDEngine.Editor.Tests.SceneFiles;

// Animator の Controller の項目は、あとから足した。空のあいだは、今あるシーンの保存を 1 バイトも変えない。
public sealed class AnimatorControllerFieldTests
{
    private const string DemoScene = "Samples/Demo/Assets/Scenes/demo_outdoor.scene";
    private const string BlendController = "Samples/Demo/Assets/VisualTests/animation/blend.controller";
    private const string WalkController = "Samples/Demo/Assets/Scenes/Walk.controller";
    private const string LayerController = "Samples/Demo/Assets/VisualTests/animation/layer.controller";
    private const string LayerMask = "Samples/Demo/Assets/VisualTests/animation/layer.mask";
    private const string ControllerGuid = "b26579e10ff948e49c17adc322c50990";
    private static readonly EntityId s_id = EntityId.Parse("aa" + new string('b', 28) + "07");

    // ファイルの全体が 1 バイトも変わらないことは、エディタを起動するテスト（DemoSceneRoundTripTests）が見る。
    // スクリプトの部品の fileID は、プロジェクトの GUID の表が無いと同じにならないため、ここでは Animator の所だけを比べる。
    [Fact]
    public void DemoScene_LoadAndSave_KeepsTheAnimatorBlock()
    {
        var serializer = new SceneSerializer(SampleScenes.LoadSchema());
        var scene = new SceneDocument();
        var folder = Directory.CreateTempSubdirectory("sdengine-animator-");
        try
        {
            serializer.Load(Path.Combine(RepoFile.Root, DemoScene), scene);
            var copy = Path.Combine(folder.FullName, "demo_outdoor.scene");
            serializer.Save(scene, copy);
            var saved = File.ReadAllText(copy);

            Assert.DoesNotContain("m_Controller", saved);
            Assert.Equal(AnimatorBlock(RepoFile.Read(DemoScene)), AnimatorBlock(saved));
        }
        finally
        {
            folder.Delete(recursive: true);
        }

        static string AnimatorBlock(string yaml)
        {
            var start = yaml.IndexOf("  m_TypeName: \"Animator\"\n", StringComparison.Ordinal);
            Assert.True(start >= 0);
            return yaml[start..yaml.IndexOf("\n---", start, StringComparison.Ordinal)];
        }
    }

    [Fact]
    public void Animator_WithoutController_WritesNoControllerLine()
    {
        var schema = SampleScenes.LoadSchema();

        var without = SceneYaml.Write(Scene(ComponentData.CreateDefault(schema, "Animator")), schema);
        var animator = ComponentData.CreateDefault(schema, "Animator");
        animator.Set("controller", new JsonObject { ["guid"] = ControllerGuid, ["fileID"] = 9100000 });
        var with = SceneYaml.Write(Scene(animator), schema);
        var read = new SceneDocument();
        read.ReplaceAll(SceneYaml.Read(with, schema));

        Assert.DoesNotContain("m_Controller", without);
        Assert.Contains("  m_Enabled: 1\n  m_Clips: []\n", without);
        Assert.Contains($"  m_Enabled: 1\n  m_Controller: {{fileID: 9100000, guid: {ControllerGuid}, type: 2}}\n  m_Clips: []\n", with);
        var controller = read.Find(s_id)!.FindComponent("Animator")!.Get("controller")!;
        Assert.Equal(ControllerGuid, controller["guid"]!.GetValue<string>());
        Assert.Equal(9100000, controller["fileID"]!.GetValue<long>());
        Assert.Equal(with, SceneYaml.Write(read, schema));

        SceneDocument Scene(ComponentData component)
        {
            var scene = new SceneDocument();
            scene.ReplaceAll(
            [
                new EntityData(s_id, null, [SceneFileFixtures.Info(schema, "Character"), SceneFileFixtures.Transform(schema, 1), component]),
            ]);
            return scene;
        }
    }

    // 画像テスト animation/blend の Controller は、手で書かずに、エディタの書き出しと同じ形で置く。
    [Fact]
    public void BlendController_MatchesTheSharedFile()
    {
        var written = AnimatorControllerSerializer.Write(Blend());

        Assert.Equal(RepoFile.Read(BlendController), written);
        var read = AnimatorControllerSerializer.Read(written, "blend.controller").Data;
        Assert.True(read.Parameters.Single().DefaultBool);
        Assert.Equal([0.0f, 0.0f], read.States.Select(state => state.Speed));
    }

    // 画像テスト animation/layer の Controller も、エディタの書き出しと同じ形で置く。
    // 2 つ目のレイヤーの値は、C# の側が持たないので、C++ のテストが確かめる。
    [Fact]
    public void LayerController_MatchesTheSharedFile()
    {
        var shared = RepoFile.Read(LayerController);

        Assert.Equal(shared, AnimatorControllerSerializer.Write(AnimatorControllerSerializer.Read(shared, "layer.controller")));
    }

    [Fact]
    public void LayerMask_MatchesTheSharedFile()
    {
        bool[] parts = [false, true, true, false, false, true, true, true, true, false, false, false, false];

        Assert.Equal(RepoFile.Read(LayerMask),
            AvatarMaskSerializer.Write(new AvatarMaskDocument("layer.mask", new AvatarMaskData { Parts = parts })));
    }

    // スクリプトの見本の Controller も、手で書かずに、エディタの書き出しと同じ形で置く。
    [Fact]
    public void WalkController_MatchesTheSharedFile()
    {
        var written = AnimatorControllerSerializer.Write(Walk());

        Assert.Equal(RepoFile.Read(WalkController), written);
        var read = AnimatorControllerSerializer.Read(written, "Walk.controller").Data;
        Assert.False(read.Parameters.Single().DefaultBool);
        Assert.Equal(101, read.DefaultState);
        Assert.Equal([false, false], read.States.SelectMany(state => state.Transitions).Select(transition => transition.HasExitTime));
    }

    // 2 つの状態の Speed を 0 にして、撮る 3 枚の違いを、混ぜる割合だけにする。
    private static AnimatorControllerDocument Blend()
    {
        return new AnimatorControllerDocument("blend.controller", new AnimatorControllerData
        {
            Parameters = [new AnimatorParameterData { Name = "Walk", Type = AnimatorParameterType.Bool, DefaultBool = true }],
            States =
            [
                new AnimatorStateData
                {
                    FileId = 101,
                    Name = "Idle",
                    Motion = new AnimatorMotionReference(0, AnimatorControllerSamples.IdleGuid, 3),
                    Speed = 0,
                    Position = new GraphPosition(300, 0),
                    Transitions =
                    [
                        new AnimatorTransitionData
                        {
                            FileId = 201,
                            Destination = 102,
                            Conditions = [new AnimatorConditionData("Walk", AnimatorConditionMode.If, 0)],
                            HasExitTime = false,
                            Duration = 1,
                        },
                    ],
                },
                new AnimatorStateData
                {
                    FileId = 102,
                    Name = "Walk",
                    Motion = new AnimatorMotionReference(0, AnimatorControllerSamples.WalkGuid, 3),
                    Speed = 0,
                    Position = new GraphPosition(300, 100),
                    Transitions =
                    [
                        new AnimatorTransitionData
                        {
                            FileId = 202,
                            Destination = 101,
                            Conditions = [new AnimatorConditionData("Walk", AnimatorConditionMode.IfNot, 0)],
                            HasExitTime = false,
                            Duration = 0.25f,
                        },
                    ],
                },
            ],
            DefaultState = 101,
        }, 401);
    }

    private static AnimatorControllerDocument Walk()
    {
        return new AnimatorControllerDocument("Walk.controller", new AnimatorControllerData
        {
            Parameters = [new AnimatorParameterData { Name = "Walk", Type = AnimatorParameterType.Bool }],
            States =
            [
                new AnimatorStateData
                {
                    FileId = 101,
                    Name = "Idle",
                    Motion = new AnimatorMotionReference(0, AnimatorControllerSamples.IdleGuid, 3),
                    Position = new GraphPosition(300, 0),
                    Transitions =
                    [
                        new AnimatorTransitionData
                        {
                            FileId = 201,
                            Destination = 102,
                            Conditions = [new AnimatorConditionData("Walk", AnimatorConditionMode.If, 0)],
                            HasExitTime = false,
                            Duration = 0.25f,
                        },
                    ],
                },
                new AnimatorStateData
                {
                    FileId = 102,
                    Name = "Walk",
                    Motion = new AnimatorMotionReference(0, AnimatorControllerSamples.WalkGuid, 3),
                    Position = new GraphPosition(300, 100),
                    Transitions =
                    [
                        new AnimatorTransitionData
                        {
                            FileId = 202,
                            Destination = 101,
                            Conditions = [new AnimatorConditionData("Walk", AnimatorConditionMode.IfNot, 0)],
                            HasExitTime = false,
                            Duration = 0.25f,
                        },
                    ],
                },
            ],
            DefaultState = 101,
        }, 401);
    }
}

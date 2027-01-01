# 配るゲームの一式（Runtime.exe、それが読むファイル、Assets/、スクリプトの DLL、player.json）を一時フォルダに作り、
# Runtime.exe がプレイヤーとして最初のシーンを再生することを確かめる。
# 一時プロジェクトも一式も、リポジトリの外に作る。リポジトリの下に置くと、SDEngine.slnx が見つかって、
# プロジェクトの根を誤っていても気づけないため。
param(
    [string]$BinDir = (Join-Path $PSScriptRoot '..\Build\bin\Debug')
)
$ErrorActionPreference = 'Stop'
$TIMEOUT_SECONDS = 120
$LOADED = 'プレイヤー: 最初のシーンを読んだ: Assets/Scenes/main.scene'
$NO_CAMERA = 'プレイヤー: 描くカメラが無い'
$GOT_KEY = 'PlayerCheckSystem got key'
$KNOWN_PHYSICS = 'PlayerCheckFixedSystem step 0.01 gravity -20'
$BROKEN_PROFILE_GUID = '5d0e1f2a3b4c4d5e8f9a0b1c2d3e4f70'
$FOUND_AUDIO = 'PlayerCheckSystem found audio clip'
# 一時のプロジェクトに置く音の GUID。PlayerCheckSystem が、この値で引く。
$AUDIO_GUID = '7a1c3e5f9b2d4f608a1c3e5f9b2d4f60'
# 音を読めなかったときに、Runtime.exe が出すエラーの頭。
$AUDIO_LOAD_ERROR = '音を読めない'
$PRODUCT_NAME = 'プレイヤー確認'
# PlayerCheckSystem が GetPersistentDataPath の値を書く行と、Runtime.exe が保存のフォルダを決めたときに書く行。
$DATA_PATH = 'PlayerCheckSystem data path '
$CHOSEN_DATA_PATH = '保存のフォルダ: '
$SWITCHED = 'シーンを切り替えたので、描画の履歴を捨てた: Assets/Scenes/switch_to.scene'
$RELEASED_UNUSED = '使わないモデルとテクスチャを捨てた: モデル 1、テクスチャ 0'
$SWITCHED_ASYNC = 'シーンを切り替えたので、描画の履歴を捨てた: Assets/Scenes/switch_async_to.scene'
$PRELOADED = 'シーンのアセットを裏で読んだ: モデル 0、画像 1'

$BinDir = (Resolve-Path $BinDir).Path
$cli = Join-Path $BinDir 'Editor.Cli.exe'
if (-not (Test-Path $cli)) {
    Write-Output "Player build FAIL: ファイルが無い: $cli"
    exit 1
}
$root = Join-Path ([IO.Path]::GetTempPath()) "sdengine-player-build-$PID"
$project = Join-Path $root 'project'
$package = Join-Path $root 'package'
$logs = Join-Path $root 'logs'
# player.json の無い、空のフォルダ。--project-dir に渡して、プレイヤーの根が変わらないことを確かめる。
$other = Join-Path $root 'other'
$runtime = Join-Path $package 'Runtime.exe'
$process = $null

Add-Type -Namespace SDEngineCheck -Name PlayerWindow -MemberDefinition @'
[DllImport("user32.dll")]
public static extern bool PostMessageW(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
'@
$WM_SETFOCUS = 0x0007
$WM_CLOSE = 0x0010
$WM_KEYDOWN = 0x0100

function Invoke-Cli {
    $output = & $cli @args --project $project 2>&1
    if ($LASTEXITCODE -ne 0) { throw "Editor.Cli $($args -join ' ') が終了コード $LASTEXITCODE で終わった: $output" }
    $output
}

# 一式を作る。
function New-PlayerPackage {
    # Invoke-Cli は標準エラーの警告も返す。結果の JSON は標準出力の 1 行だけ。
    $lines = @(Invoke-Cli build player Assets/Scenes/main.scene --out $package)
    $json = @($lines | Where-Object { $_ -isnot [Management.Automation.ErrorRecord] }) -join "`n"
    if (-not ($json | ConvertFrom-Json).ok) { throw "build player が失敗した: $lines" }
}

# フォルダの下のファイルの相対パスの一覧。
function Get-RelativeFiles([string]$Folder, [string]$Filter = '*') {
    if (-not (Test-Path $Folder)) { return }
    Get-ChildItem $Folder -Recurse -File -Force -Filter $Filter |
        ForEach-Object { [IO.Path]::GetRelativePath($Folder, $_.FullName) }
}

function Assert-SameNames([string]$What, [string[]]$Expected, [string[]]$Actual) {
    if ($Expected.Count -eq 0) { throw "${What}: 比べる元が空" }
    $differences = @(Compare-Object $Expected @($Actual | Where-Object { $_ }) | ForEach-Object { "$($_.SideIndicator) $($_.InputObject)" })
    if ($differences.Count -gt 0) { throw "${What}: 一式の中身が違う（<= は足りない、=> は余計）: $($differences -join ', ')" }
}

# 開発機の Runtime.exe は、元のフォルダの Shaders/ と Resources/ を読む。写し漏れは起動だけでは見つからないので、中身を比べる。
function Assert-PackageContents {
    Assert-SameNames '直下' @(
        'Assets', 'D3D12', 'Fonts', 'Library', 'Resources', 'Shaders', 'Runtime.exe', 'SDEngine.dll',
        'dxcompiler.dll', 'dxil.dll', 'WinPixEventRuntime.dll', 'player.json', 'ThirdPartyNotices.txt'
    ) (Get-ChildItem $package -Force).Name
    foreach ($folder in 'Shaders', 'Resources', 'Fonts') {
        Assert-SameNames $folder (Get-RelativeFiles (Join-Path $BinDir $folder)) (Get-RelativeFiles (Join-Path $package $folder))
    }
    Assert-SameNames 'D3D12' (Get-RelativeFiles (Join-Path $BinDir 'D3D12') '*.dll') (Get-RelativeFiles (Join-Path $package 'D3D12'))
    Assert-SameNames 'Library' @('ScriptAssemblies\Assembly-Cpp.dll') (Get-RelativeFiles (Join-Path $package 'Library'))
    # 表示の無いゲームを配ると、外部のライブラリのライセンスに反する。エディタだけが使うものは、ゲームに入っていないので載せない
    $notices = Get-Content -LiteralPath (Join-Path $package 'ThirdPartyNotices.txt') -Raw
    foreach ($text in 'Dear ImGui', 'Jolt Physics', 'Permission is hereby granted') {
        if (-not $notices.Contains($text)) { throw "ThirdPartyNotices.txt に $text が無い" }
    }
    if ($notices.Contains('AvalonDock')) { throw 'ThirdPartyNotices.txt に、エディタだけが使う AvalonDock がある' }
}

function Set-PlayerJson([string]$Content) {
    Set-Content -Path (Join-Path $package 'player.json') -Encoding utf8NoBOM -Value $Content
}

function Set-StartScene([string]$Scene) {
    Set-PlayerJson (@{ startScene = $Scene } | ConvertTo-Json -Compress)
}

# Data は保存のフォルダ。利用者の本物のセーブデータに触らないよう、一時フォルダを既定にする。空なら渡さない。
function Start-Player([string]$Name, [string[]]$Arguments, [string]$Exe = $runtime, [string]$Data = (Join-Path $root "data\$Name")) {
    $parameters = @{
        FilePath               = $Exe
        PassThru               = $true
        NoNewWindow            = $true
        WorkingDirectory       = $package
        RedirectStandardOutput = (Join-Path $logs "$Name.out")
        RedirectStandardError  = (Join-Path $logs "$Name.err")
    }
    $all = @($Arguments | Where-Object { $_ })
    if ($Data) { $all += '--persistent-data-dir', "`"$Data`"" }
    if ($all.Count -gt 0) { $parameters.ArgumentList = $all }
    $script:process = Start-Process @parameters
}

# 情報のログは標準出力に、警告とエラーのログは標準エラーに出る。行の有無も行数も、2 つを合わせた行で確かめる。
function Get-PlayerLog([string]$Name) {
    @('out', 'err' | ForEach-Object { Join-Path $logs "$Name.$_" } | Where-Object { Test-Path $_ } |
            ForEach-Object { Get-Content $_ })
}

# Text を含む行。動いている途中のログがまだ空だと、Lines は null になる。パイプは null を 1 つの要素として流し、
# null の Contains を呼んで失敗するので、foreach で回す（null なら 1 回も回らない）。
function Select-Line([string[]]$Lines, [string]$Text) {
    foreach ($line in $Lines) {
        if ($line.Contains($Text)) { $line }
    }
}

function Get-LineCount([string[]]$Lines, [string]$Text) {
    @(Select-Line $Lines $Text).Count
}

function Assert-LineCount([string]$Name, [string[]]$Lines, [string]$Text, [int]$Expected) {
    $count = Get-LineCount $Lines $Text
    if ($count -ne $Expected) {
        $tail = ($Lines | Select-Object -Last 5) -join ' / '
        throw "${Name}: 「$Text」のログが $count 行ある（期待は $Expected 行。最後の行: $tail）"
    }
}

function Assert-HasLine([string]$Name, [string[]]$Lines, [string]$Text) {
    if ((Get-LineCount $Lines $Text) -eq 0) {
        throw "${Name}: 「$Text」のログが無い（最後の行: $(($Lines | Select-Object -Last 5) -join ' / ')）"
    }
}

# Runtime.exe を終わりまで動かし、終了コードを確かめて、ログの行を返す。
function Invoke-Player([string]$Name, [int]$ExpectedExitCode, [string[]]$Arguments = @('--frames', '30'), [string]$Exe = $runtime,
    [string]$Data = (Join-Path $root "data\$Name")) {
    Start-Player $Name $Arguments $Exe $Data
    if (-not $script:process.WaitForExit($TIMEOUT_SECONDS * 1000)) {
        throw "${Name}: Runtime.exe が $TIMEOUT_SECONDS 秒で終わらない"
    }
    $lines = Get-PlayerLog $Name
    if ($script:process.ExitCode -ne $ExpectedExitCode) {
        $tail = ($lines | Select-Object -Last 5) -join ' / '
        throw "${Name}: 終了コードが $($script:process.ExitCode)（期待は $ExpectedExitCode。最後の行: $tail）"
    }
    $lines
}

# ログに Text が出るまで待つ。出る前にプロセスが終わるか、上限を超えたら失敗。
function Wait-PlayerLog([string]$Name, [string]$Text) {
    $deadline = (Get-Date).AddSeconds($TIMEOUT_SECONDS)
    while ((Get-Date) -lt $deadline) {
        # ログの行を待つ間隔。プロセスが終わっていたら、すぐに戻る。
        $exited = $script:process.WaitForExit(200)
        if ((Get-LineCount (Get-PlayerLog $Name) $Text) -gt 0) { return }
        if ($exited) { throw "${Name}: 「$Text」のログが出る前に Runtime.exe が終わった" }
    }
    $tail = (Get-PlayerLog $Name | Select-Object -Last 5) -join ' / '
    throw "${Name}: 「$Text」のログが $TIMEOUT_SECONDS 秒で出ない（最後の行: $tail）"
}

# Prefix で始まる行のパスが、どれも一式の中か。区切りと、大文字と小文字の違いは無視する。
function Assert-PathInPackage([string]$Name, [string[]]$Lines, [string]$Prefix) {
    $expected = $package.Replace('\', '/').TrimEnd('/').ToLowerInvariant()
    $found = @(Select-Line $Lines $Prefix)
    if ($found.Count -eq 0) { throw "${Name}: 「$Prefix」のログが無い" }
    foreach ($line in $found) {
        if (-not $line.Replace('\', '/').ToLowerInvariant().Contains($expected)) {
            throw "${Name}: 一式の外を読んでいる: $line"
        }
    }
}

# Prefix のあとに書かれたパス。行は 1 つだけのはず。区切りは / にそろえる。
function Get-LoggedPath([string]$Name, [string[]]$Lines, [string]$Prefix) {
    Assert-LineCount $Name $Lines $Prefix 1
    $line = @(Select-Line $Lines $Prefix)[0]
    $line.Substring($line.IndexOf($Prefix) + $Prefix.Length).Replace('\', '/')
}

# この確かめが、利用者の本物の保存のフォルダを作らないかを見る場所。
$realDataFolders = '確認会社', 'DefaultCompany\package' | ForEach-Object { Join-Path $env:USERPROFILE "AppData\LocalLow\$_" }
$existingDataFolders = @($realDataFolders | Where-Object { Test-Path -LiteralPath $_ })

try {
    New-Item -ItemType Directory -Force (Join-Path $project 'Assets\Scenes'), (Join-Path $project 'Assets\Scripts'),
        (Join-Path $project 'Assets\Tests'), (Join-Path $project 'Assets\Settings'), $logs, $other | Out-Null
    Invoke-Cli asset create scene Assets/Scenes --name main | Out-Null
    Invoke-Cli create Assets/Scenes/main.scene Cube | Out-Null
    $settings = Join-Path $project 'Assets\Settings'
    Copy-Item (Join-Path $PSScriptRoot '..\Samples\Demo\Assets\Settings\DefaultPipeline.renderpipeline*') $settings
    Copy-Item (Join-Path $PSScriptRoot 'Data\PhysicsManager\known.asset') (Join-Path $settings 'PhysicsManager.asset')
    # 会社名、製品名、版。build player が player.json に写し、窓の題名に製品名が出る。
    Invoke-Cli projectsettings create Assets/Settings | Out-Null
    Invoke-Cli projectsettings set companyName '確認会社' | Out-Null
    Invoke-Cli projectsettings set productName $PRODUCT_NAME | Out-Null
    Invoke-Cli projectsettings set bundleVersion '1.2.3' | Out-Null

    # 音のファイル。一式に入ることと、プレイヤーが GUID から読めることを確かめる。
    $audio = Join-Path $project 'Assets\Audio'
    New-Item -ItemType Directory -Force $audio | Out-Null
    Copy-Item (Join-Path $PSScriptRoot 'Data\Audio\sine440_mono.ogg') $audio
    Set-Content -Path (Join-Path $audio 'sine440_mono.ogg.meta') -Encoding utf8NoBOM -NoNewline `
        -Value "fileFormatVersion: 2`nguid: $AUDIO_GUID`nAudioImporter:`n  userData: `"`"`n"

    # 壊れた Volume Profile を引く Volume。Profile をファイルから引いたことが、警告のログで分かる。
    Set-Content -Path (Join-Path $settings 'broken.volumeprofile') -Encoding utf8NoBOM -NoNewline -Value '[broken'
    Copy-Item (Join-Path $PSScriptRoot 'Data\VolumeProfile\player_bloom.volumeprofile.meta') `
        (Join-Path $settings 'broken.volumeprofile.meta')
    $volume = ((Invoke-Cli create Assets/Scenes/main.scene GlobalVolume) -join "`n" | ConvertFrom-Json).id
    Invoke-Cli set-field Assets/Scenes/main.scene $volume Volume.profile "`"$BROKEN_PROFILE_GUID`"" | Out-Null

    # カメラの無いシーン。
    Invoke-Cli asset create scene Assets/Scenes --name nocamera | Out-Null
    $entities = ((Invoke-Cli list Assets/Scenes/nocamera.scene) -join "`n" | ConvertFrom-Json).entities
    $camera = @($entities | Where-Object { $_.name -eq 'Main Camera' })
    if ($camera.Count -ne 1) { throw "新しいシーンの Main Camera が $($camera.Count) 個ある" }
    Invoke-Cli delete Assets/Scenes/nocamera.scene $camera[0].id | Out-Null
    Set-Content -Path (Join-Path $project 'Assets\Scenes\broken.scene') -Encoding utf8NoBOM -NoNewline -Value '[broken'

    # シーンの切り替えを確かめる 2 つのシーン。切り替える先は、エンティティの名前で渡す。
    Invoke-Cli asset create scene Assets/Scenes --name switch_from | Out-Null
    Invoke-Cli create Assets/Scenes/switch_from.scene Cube | Out-Null
    # 切り替える前のシーンだけが使うモデル。切り替えたあとに、使わないモデルとして捨てられる。
    $models = Join-Path $project 'Assets\Models'
    New-Item -ItemType Directory -Force -Path $models | Out-Null
    foreach ($name in 'barrel.gltf', 'barrel.gltf.meta', 'barrel.bin', 'hexagons_medieval.png') {
        Copy-Item (Join-Path $PSScriptRoot "Data\Placement\$name") $models
    }
    $barrel = ((Invoke-Cli create Assets/Scenes/switch_from.scene Cube) -join "`n" | ConvertFrom-Json).id
    Invoke-Cli set-field Assets/Scenes/switch_from.scene $barrel MeshFilter.mesh '{"guid":"b4a11e10000000000000000000000001","fileID":4300000}' | Out-Null
    $switcher = ((Invoke-Cli create Assets/Scenes/switch_from.scene CreateEmpty) -join "`n" | ConvertFrom-Json).id
    Invoke-Cli rename Assets/Scenes/switch_from.scene $switcher 'SwitchTo:switch_to' | Out-Null
    Invoke-Cli asset create scene Assets/Scenes --name switch_to | Out-Null
    Invoke-Cli create Assets/Scenes/switch_to.scene Sphere | Out-Null
    # 裏で読む切り替え。始めるシーンには、メッシュ、カメラ、UI を置かない。シーンを描かないフレームでも、転送が進むことを見る。
    # 移る先の Button は内蔵の画像を使うので、転送が 1 枚ある。
    Invoke-Cli asset create scene Assets/Scenes --name switch_async_from | Out-Null
    $entities = ((Invoke-Cli list Assets/Scenes/switch_async_from.scene) -join "`n" | ConvertFrom-Json).entities
    $camera = @($entities | Where-Object { $_.name -eq 'Main Camera' })
    if ($camera.Count -ne 1) { throw "新しいシーンの Main Camera が $($camera.Count) 個ある" }
    Invoke-Cli delete Assets/Scenes/switch_async_from.scene $camera[0].id | Out-Null
    $switcher = ((Invoke-Cli create Assets/Scenes/switch_async_from.scene CreateEmpty) -join "`n" | ConvertFrom-Json).id
    Invoke-Cli rename Assets/Scenes/switch_async_from.scene $switcher 'SwitchAsyncTo:switch_async_to' | Out-Null
    Invoke-Cli asset create scene Assets/Scenes --name switch_async_to | Out-Null
    Invoke-Cli create Assets/Scenes/switch_async_to.scene Button | Out-Null
    # 書き出すシーンの一覧。build player が player.json に写す。最初のシーンの main を最後に置き、並びが保たれることも分かる。
    $listed = 'switch_from', 'switch_to', 'switch_async_to', 'main' | ForEach-Object { "Assets/Scenes/$_.scene" }
    foreach ($scene in $listed) { Invoke-Cli buildscene add $scene | Out-Null }

    # 再生中だけ動くシステム。シーンを読んだこと、アニメーションの提供者があること、音を読めたこと、
    # キーが届いたことをログに書く。
    $playerCheckSystem = @'
#include <format>
#include <vector>

#include "Core/FrameTiming.h"
#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/StringConversion.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/Application.h"
#include "Scene/Audio/AudioClipProvider.h"
#include "Scene/Input.h"
#include "Scene/KeyCode.h"
#include "Scene/NamedFieldAccess.h"
#include "Scene/PlayerPrefs.h"
#include "Scene/System.h"
#include "Scene/UI/ScrollRectState.h"
#include "Scene/UI/UiContentProvider.h"
#include "Scene/SystemRegistry.h"

namespace PlayerCheck
{
    struct PlayerCheckSystem final : SDEngine::Scene::ISystem
    {
        bool found_mesh = false;
        bool found_animation_provider = false;
        bool found_ui_content_provider = false;
        bool found_audio_clip = false;
        std::vector<SDEngine::Guid> stack;

        void Update(SDEngine::Scene::SystemContext& context) override
        {
            if (!this->found_mesh)
            {
                if (const auto mesh =
                        SDEngine::Scene::FindFirstWithComponent(context.scene, "MeshRenderer", this->stack))
                {
                    SDEngine::LogInfo("PlayerCheckSystem found mesh");
                    SDEngine::LogInfo(std::format(
                        "PlayerCheckSystem data path {}",
                        SDEngine::ToUtf8(SDEngine::Scene::Application::GetPersistentDataPath().generic_wstring())));
                    const int32_t launches = SDEngine::Scene::PlayerPrefs::GetInt("Launches") + 1;
                    SDEngine::Scene::PlayerPrefs::SetInt("Launches", launches);
                    SDEngine::LogInfo(std::format("PlayerCheckSystem launches {}", launches));
                    this->found_mesh = true;
                    // Scroll Rect が無いので、書けずに (0, 0) が返る。DLL からリンクできることを見る。
                    if (!SDEngine::Scene::SetScrollPosition(*mesh, {1.0f, 1.0f}) &&
                        SDEngine::Scene::GetScrollPosition(*mesh) == SDEngine::Vector2{})
                    {
                        SDEngine::LogInfo("PlayerCheckSystem called scroll functions");
                    }
                }
            }
            if (!this->found_animation_provider && SDEngine::Scene::GetAnimationProvider() != nullptr)
            {
                SDEngine::LogInfo("PlayerCheckSystem found animation provider");
                this->found_animation_provider = true;
            }
            if (!this->found_ui_content_provider && SDEngine::Scene::GetUiContentProvider() != nullptr)
            {
                SDEngine::LogInfo("PlayerCheckSystem found ui content provider");
                this->found_ui_content_provider = true;
            }
            SDEngine::Scene::IAudioClipProvider* const audio_clips = SDEngine::Scene::GetAudioClipProvider();
            const auto audio_guid = SDEngine::Guid::Parse("AUDIO_GUID_PLACEHOLDER");
            if (!this->found_audio_clip && audio_clips != nullptr && audio_guid.has_value())
            {
                // 読み終わるまでは Loading が返るので、フレームごとに引き直す。
                const SDEngine::Scene::AudioClipLookup lookup =
                    audio_clips->Find(SDEngine::AssetRef{.guid = *audio_guid, .file_id = 0});
                if (lookup.state == SDEngine::Scene::AudioClipState::Ready)
                {
                    SDEngine::LogInfo(std::format("PlayerCheckSystem found audio clip ({:.3f} s)",
                                                  lookup.clip->GetLengthSeconds()));
                    this->found_audio_clip = true;
                }
            }
            if (SDEngine::Scene::Input(context.play_input).GetKeyDown(SDEngine::Scene::KeyCode::A))
            {
                SDEngine::LogInfo("PlayerCheckSystem got key");
            }
        }
    };

    SDENGINE_SYSTEM(PlayerCheckSystem, SDEngine::FrameTiming::Simulation, .after = {"TransformSystem"})
}
'@
    Set-Content -Path (Join-Path $project 'Assets\Scripts\PlayerCheckSystem.cpp') -Encoding utf8NoBOM `
        -Value $playerCheckSystem.Replace('AUDIO_GUID_PLACEHOLDER', $AUDIO_GUID)
    # 物理の設定が届いたことをログに書くシステム。既定の値と違うので、写し漏れも分かる。
    Set-Content -Path (Join-Path $project 'Assets\Scripts\PlayerCheckFixedSystem.cpp') -Encoding utf8NoBOM -Value @'
#include <format>

#include "Asset/PhysicsManagerFile.h"
#include "Core/FrameTiming.h"
#include "Core/Log.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace PlayerCheck
{
    struct PlayerCheckFixedSystem final : SDEngine::Scene::ISystem
    {
        float step = 0.0f;
        float gravity = 0.0f;

        void Update(SDEngine::Scene::SystemContext& context) override
        {
            const float new_step = context.time.delta_seconds;
            const float new_gravity = context.physics_settings->gravity.y;
            if (new_step != this->step || new_gravity != this->gravity)
            {
                this->step = new_step;
                this->gravity = new_gravity;
                SDEngine::LogInfo(std::format("PlayerCheckFixedSystem step {} gravity {}", new_step, new_gravity));
            }
        }
    };

    SDENGINE_SYSTEM(PlayerCheckFixedSystem, SDEngine::FrameTiming::FixedUpdate)
}
'@
    # 名前が SwitchTo:<シーン> のエンティティがあれば、そのシーンへ切り替える。このエンティティの無いシーンでは何もしない。
    Set-Content -Path (Join-Path $project 'Assets\Scripts\SceneSwitchCheckSystem.cpp') -Encoding utf8NoBOM -Value @'
#include <string_view>

#include "Core/FrameTiming.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include <memory>
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneManager.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace PlayerCheck
{
    struct SceneSwitchCheckSystem final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            constexpr std::string_view PREFIX = "SwitchTo:";
            constexpr std::string_view ASYNC_PREFIX = "SwitchAsyncTo:";
            if (context.scene_manager == nullptr)
            {
                return;
            }
            context.scene.ForEach<SDEngine::Scene::EntityInfo>([this, &context, PREFIX, ASYNC_PREFIX](SDEngine::Scene::Entity entity) {
                const std::string_view name = entity.Read<SDEngine::Scene::EntityInfo>().name;
                if (name.starts_with(PREFIX))
                {
                    context.scene_manager->LoadScene(name.substr(PREFIX.size()));
                }
                // 毎フレーム頼むと、読み終わるまでのフレームの数だけ依頼が貯まる。
                if (name.starts_with(ASYNC_PREFIX) && !this->is_async_requested)
                {
                    this->is_async_requested = true;
                    this->async_operation = context.scene_manager->LoadSceneAsync(name.substr(ASYNC_PREFIX.size()));
                }
            });
        }

        bool is_async_requested = false;
        std::shared_ptr<SDEngine::Scene::SceneLoadOperation> async_operation;
    };

    SDENGINE_SYSTEM(SceneSwitchCheckSystem, SDEngine::FrameTiming::Simulation, .after = {"TransformSystem"})
}
'@
    # テスト用のアセンブリ。一式に DLL を置いても、プレイヤーが読まないことを確かめる。
    Set-Content -Path (Join-Path $project 'Assets\Tests\PlayerCheckTests.asmdef') -Encoding utf8NoBOM `
        -Value '{"testAssembly": true}'
    Set-Content -Path (Join-Path $project 'Assets\Tests\PlayerCheckTestSystem.cpp') -Encoding utf8NoBOM -Value @'
#include "Core/FrameTiming.h"
#include "Core/Log.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace PlayerCheckTests
{
    struct PlayerCheckTestSystem final : SDEngine::Scene::ISystem
    {
        bool logged = false;

        void Update(SDEngine::Scene::SystemContext&) override
        {
            if (!this->logged)
            {
                SDEngine::LogInfo("PlayerCheckTestSystem loaded");
                this->logged = true;
            }
        }
    };

    SDENGINE_SYSTEM(PlayerCheckTestSystem, SDEngine::FrameTiming::Simulation, .after = {"TransformSystem"})
}
'@
    $build = (Invoke-Cli script build) -join "`n"
    if (-not ($build | ConvertFrom-Json).ok) { throw "スクリプトのビルドが失敗した: $build" }
    $testAssemblies = @(Get-ChildItem (Join-Path $project 'Library\TestAssemblies') -Filter *.dll -ErrorAction Ignore)
    if (@(Get-ChildItem (Join-Path $project 'Library\ScriptAssemblies') -Filter *.dll -ErrorAction Ignore).Count -eq 0) {
        throw 'スクリプトの DLL が Library/ScriptAssemblies にできていない'
    }
    if ($testAssemblies.Count -eq 0) { throw 'テスト用の DLL が Library/TestAssemblies にできていない' }

    New-PlayerPackage
    Assert-PackageContents
    # あとの確かめが player.json を書き換えるので、build player が書いた中身を控える。
    $playerConfig = Get-Content (Join-Path $package 'player.json') -Raw | ConvertFrom-Json
    if ($playerConfig.startScene -cne 'Assets/Scenes/main.scene' -or ($playerConfig.scenes -join ', ') -cne ($listed -join ', ') -or
        $playerConfig.companyName -cne '確認会社' -or $playerConfig.productName -cne $PRODUCT_NAME -or $playerConfig.version -cne '1.2.3') {
        throw "player.json の中身が違う: $($playerConfig | ConvertTo-Json -Compress)"
    }
    # 開発機では、元のフォルダの Resources/ を読むので、写し漏れは起動だけでは見つからない。
    if (-not (Test-Path (Join-Path $package 'Assets\Audio\sine440_mono.ogg'))) {
        throw '一式に Assets\Audio\sine440_mono.ogg が無い'
    }
    if (-not (Test-Path (Join-Path $package 'Resources\PostProcess\FilmGrain\Thin1.png'))) {
        throw '一式に Resources\PostProcess\FilmGrain\Thin1.png が無い'
    }
    # ゲーム内 UI の既定の画像。ビルドの出力に無ければ、配るエディタの一式にも入らない。
    foreach ($folder in $BinDir, $package) {
        $sprite = Get-Item -LiteralPath (Join-Path $folder 'Resources\UI\RoundedRect.png') -ErrorAction Ignore
        if ($null -eq $sprite -or $sprite.Length -eq 0) {
            throw "Resources\UI\RoundedRect.png が無いか、空: $folder"
        }
    }
    # 読まないことを確かめるために、わざと置く。
    New-Item -ItemType Directory -Force (Join-Path $package 'Library\TestAssemblies') | Out-Null
    Copy-Item $testAssemblies.FullName (Join-Path $package 'Library\TestAssemblies')

    $lines = Invoke-Player 'main' 0
    Assert-LineCount 'main' $lines $LOADED 1
    Assert-LineCount 'main' $lines 'PlayerCheckSystem found mesh' 1
    Assert-LineCount 'main' $lines 'PlayerCheckSystem called scroll functions' 1
    Assert-LineCount 'main' $lines 'PlayerCheckSystem found animation provider' 1
    Assert-LineCount 'main' $lines 'PlayerCheckSystem found ui content provider' 1
    Assert-LineCount 'main' $lines 'プレイヤー: Volume Profile を読めない: Assets/Settings/broken.volumeprofile' 1
    Assert-LineCount 'main' $lines $NO_CAMERA 0
    Assert-LineCount 'main' $lines 'PlayerCheckTestSystem loaded' 0
    Assert-LineCount 'main' $lines 'エディタにつないだ' 0
    Assert-PathInPackage 'main' $lines 'GUID の表: '
    Assert-PathInPackage 'main' $lines 'シェーダのフォルダ: '
    Assert-LineCount 'main' $lines $KNOWN_PHYSICS 1
    Assert-PathInPackage 'main' $lines '物理の設定: '
    $mainData = Join-Path $root 'data\main'
    $dataPath = Get-LoggedPath 'main' $lines $DATA_PATH
    if ($dataPath -ine $mainData.Replace('\', '/')) { throw "main: 保存のフォルダが $dataPath（期待は $mainData）" }
    if (-not (Test-Path -LiteralPath $mainData -PathType Container)) { throw "main: 保存のフォルダができていない: $mainData" }

    $lines = Invoke-Player 'project-dir' 0 @('--frames', '30', '--project-dir', $other)
    Assert-LineCount 'project-dir' $lines $LOADED 1
    Assert-LineCount 'project-dir' $lines 'プレイヤーでは --project-dir を使わない' 1
    Assert-PathInPackage 'project-dir' $lines 'GUID の表: '

    # 窓の題名。player.json を書き換える前に、build player が書いた製品名で見る。
    Start-Player 'title' @()
    # 最初のシーンを読んだログは窓を作る前に出るので、システムのログを待つ。
    Wait-PlayerLog 'title' 'PlayerCheckSystem found mesh'
    $process.Refresh()
    if ($process.MainWindowTitle -cne $PRODUCT_NAME) {
        throw "title: 窓の題名が「$($process.MainWindowTitle)」（期待は「$PRODUCT_NAME」）"
    }
    [SDEngineCheck.PlayerWindow]::PostMessageW($process.MainWindowHandle, $WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
    if (-not $process.WaitForExit($TIMEOUT_SECONDS * 1000)) { throw "title: 窓を閉じても、$TIMEOUT_SECONDS 秒で終わらない" }
    if ($process.ExitCode -ne 0) {
        throw "title: 終了コードが $($process.ExitCode)（最後の行: $((Get-PlayerLog 'title' | Select-Object -Last 5) -join ' / ')）"
    }

    # 同じ保存のフォルダで 2 回起動する。Save を呼ばずに閉じても、値が残る。
    $prefsData = Join-Path $root 'data\prefs'
    $lines = Invoke-Player 'prefs-first' 0 -Data $prefsData
    Assert-LineCount 'prefs-first' $lines 'PlayerCheckSystem launches 1' 1
    $lines = Invoke-Player 'prefs-second' 0 -Data $prefsData
    Assert-LineCount 'prefs-second' $lines 'PlayerCheckSystem launches 2' 1

    # 引数の無いゲームの保存のフォルダ。シーンを読めずに終わるので、スクリプトは動かず、本物のフォルダはできない。
    $playerConfig.startScene = 'Assets/Scenes/none.scene'
    Set-PlayerJson ($playerConfig | ConvertTo-Json -Compress)
    $playerDataPath = Get-LoggedPath 'data-path' (Invoke-Player 'data-path' 2 -Data '') $CHOSEN_DATA_PATH
    if (-not $playerDataPath.EndsWith("/AppData/LocalLow/確認会社/$PRODUCT_NAME")) {
        throw "data-path: 保存のフォルダが違う: $playerDataPath"
    }

    Set-StartScene 'Assets/Scenes/nocamera.scene'
    $lines = Invoke-Player 'nocamera' 0
    Assert-LineCount 'nocamera' $lines $NO_CAMERA 1

    Set-StartScene 'Assets/Scenes/none.scene'
    $lines = Invoke-Player 'none' 2
    Assert-HasLine 'none' $lines 'プレイヤー: 最初のシーンを開けない: Assets/Scenes/none.scene'
    Assert-LineCount 'none' $lines '最初のシーンを読んだ' 0

    Set-StartScene 'Assets/Scenes/broken.scene'
    $lines = Invoke-Player 'broken-scene' 2
    Assert-HasLine 'broken-scene' $lines 'プレイヤー: 最初のシーンを読めない'

    Set-PlayerJson '{'
    $lines = Invoke-Player 'broken-json' 2
    Assert-HasLine 'broken-json' $lines 'JSON として読めない'

    # 入力。本物のキーボードは使わず、窓にメッセージを送る。
    Set-StartScene 'Assets/Scenes/main.scene'
    Start-Player 'input' @()
    Wait-PlayerLog 'input' 'PlayerCheckSystem found mesh'
    # 音はワーカーで読むので、決まったフレーム数では待たない。
    Wait-PlayerLog 'input' $FOUND_AUDIO
    # 文字の入力の頼み（日本語入力を使うか）は、書き出したゲームでは最上位の窓に渡る。
    Wait-PlayerLog 'input' '文字の入力の頼みを新しい窓に渡した'
    $process.Refresh()
    $window = $process.MainWindowHandle
    if ($window -eq [IntPtr]::Zero) { throw 'input: Runtime.exe の窓が見つからない' }
    # 窓を出した直後は、OS が本物のフォーカスの知らせを送ることがある。送ったキーの後ろに、フォーカスを失った知らせが
    # 入ると、押したキーが消える。そのため、ログが出るまで送り直す。キーが残っていれば、送り直しても押した扱いは増えない。
    $deadline = (Get-Date).AddSeconds($TIMEOUT_SECONDS)
    while ((Get-LineCount (Get-PlayerLog 'input') $GOT_KEY) -eq 0) {
        if ((Get-Date) -ge $deadline) {
            $tail = (Get-PlayerLog 'input' | Select-Object -Last 5) -join ' / '
            throw "input: 「$GOT_KEY」のログが $TIMEOUT_SECONDS 秒で出ない（最後の行: $tail）"
        }
        foreach ($message in @($WM_SETFOCUS, 0), @($WM_KEYDOWN, 0x41)) {
            if (-not [SDEngineCheck.PlayerWindow]::PostMessageW($window, $message[0], [IntPtr]$message[1], [IntPtr]::Zero)) {
                throw 'input: 窓にメッセージを送れない'
            }
        }
        # 次に送り直すまでの間隔。プロセスが終わっていたら、すぐに戻る。
        if ($process.WaitForExit(2000)) { throw "input: 「$GOT_KEY」のログが出る前に Runtime.exe が終わった" }
    }

    # 再生中に物理の設定を変えると、読み直す。エディタの保存と同じく、一時ファイルから置き換える。
    Wait-PlayerLog 'input' $KNOWN_PHYSICS
    $physics = Join-Path $package 'Assets\Settings\PhysicsManager.asset'
    $text = (Get-Content $physics -Raw).Replace('y: -20,', 'y: -5,').Replace('m_FixedTimestep: 0.01', 'm_FixedTimestep: 0.05')
    Set-Content -Path "$physics.tmp" -Encoding utf8NoBOM -NoNewline -Value $text
    Move-Item -Force "$physics.tmp" $physics
    Wait-PlayerLog 'input' 'PlayerCheckFixedSystem step 0.05 gravity -5'

    [SDEngineCheck.PlayerWindow]::PostMessageW($window, $WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
    if (-not $process.WaitForExit($TIMEOUT_SECONDS * 1000)) { throw "input: 窓を閉じても、$TIMEOUT_SECONDS 秒で終わらない" }
    $lines = Get-PlayerLog 'input'
    if ($process.ExitCode -ne 0) {
        throw "input: 終了コードが $($process.ExitCode)（最後の行: $(($lines | Select-Object -Last 5) -join ' / ')）"
    }
    Assert-LineCount 'input' $lines $GOT_KEY 1
    Assert-LineCount 'input' $lines $FOUND_AUDIO 1
    Assert-LineCount 'input' $lines $AUDIO_LOAD_ERROR 0

    # シーンの切り替え。build player が書いた scenes だけで引けるように、一覧のアセットを消す。
    Remove-Item (Join-Path $package 'Assets\Settings\EditorBuildSettings.asset')
    $playerConfig.startScene = 'Assets/Scenes/switch_from.scene'
    Set-PlayerJson ($playerConfig | ConvertTo-Json -Compress)
    $lines = Invoke-Player 'switch' 0
    Assert-LineCount 'switch' $lines $SWITCHED 1
    # 窓の入口が、使わないモデルを捨てる。樽の画像はモデルが持つので、テクスチャの数に入らない。
    Assert-LineCount 'switch' $lines $RELEASED_UNUSED 1
    Assert-LineCount 'switch' $lines '[ERROR]' 0

    # 裏で読む切り替え。読み終わるフレームは決まらないので、切り替えたログを待ってから窓を閉じる。
    $playerConfig.startScene = 'Assets/Scenes/switch_async_from.scene'
    Set-PlayerJson ($playerConfig | ConvertTo-Json -Compress)
    Start-Player 'switch-async' @()
    Wait-PlayerLog 'switch-async' $SWITCHED_ASYNC
    $process.Refresh()
    [SDEngineCheck.PlayerWindow]::PostMessageW($process.MainWindowHandle, $WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
    if (-not $process.WaitForExit($TIMEOUT_SECONDS * 1000)) { throw "switch-async: 窓を閉じても、$TIMEOUT_SECONDS 秒で終わらない" }
    $lines = Get-PlayerLog 'switch-async'
    if ($process.ExitCode -ne 0) {
        throw "switch-async: 終了コードが $($process.ExitCode)（最後の行: $(($lines | Select-Object -Last 5) -join ' / ')）"
    }
    Assert-LineCount 'switch-async' $lines $SWITCHED_ASYNC 1
    Assert-LineCount 'switch-async' $lines $PRELOADED 1
    Assert-LineCount 'switch-async' $lines '[ERROR]' 0

    # 切り替えた直後の絵が、切り替える先のシーンから始めた絵と同じか。開発用の Runtime.exe を、窓なしで動かす。
    $devRuntime = Join-Path $BinDir 'Runtime.exe'
    # --compare は、比べる画像の 1 つ上のフォルダから、許容値を読む。
    $images = Join-Path $root 'compare\images'
    New-Item -ItemType Directory -Force $images | Out-Null
    Copy-Item (Join-Path $PSScriptRoot 'tolerances.json') (Join-Path $root 'compare')
    $fresh = Join-Path $images 'fresh.png'
    $headless = @('--project-dir', "`"$project`"", '--fixed-delta', '0.02', '--resolution', '128x128', '--debug-layer')
    $switchFrom = "`"$(Join-Path $project 'Assets\Scenes\switch_from.scene')`""
    $switchTo = "`"$(Join-Path $project 'Assets\Scenes\switch_to.scene')`""
    $lines = Invoke-Player 'switch-fresh' 0 (@('--scene', $switchTo, '--frames', '1', '--capture', "`"$fresh`"") + $headless) $devRuntime -Data ''
    # --scene の起動は一時のフォルダを使い、終わると消す。
    $dataPath = Get-LoggedPath 'switch-fresh' $lines $DATA_PATH
    if (-not $dataPath.EndsWith("/SDEngine/PersistentData/$($process.Id)")) { throw "switch-fresh: 一時の保存のフォルダでない: $dataPath" }
    if (Test-Path -LiteralPath $dataPath) { throw "switch-fresh: 一時の保存のフォルダが残っている: $dataPath" }
    $lines = Invoke-Player 'switch-headless' 0 (@('--scene', $switchFrom, '--frames', '2', '--compare', "`"$fresh`"") + $headless) $devRuntime
    Assert-LineCount 'switch-headless' $lines $SWITCHED 1
    Assert-LineCount 'switch-headless' $lines $RELEASED_UNUSED 1
    # 2 つのシーンの絵が同じなら、上の比べは何も確かめていない。切り替える前の絵は、合わないこと。
    Invoke-Player 'switch-differs' 1 (@('--scene', $switchFrom, '--frames', '1', '--compare', "`"$fresh`"") + $headless) $devRuntime | Out-Null

    # 書き出すシーンの一覧。player.json の無い、開発用の Runtime.exe で見る。一式を作ったあとに置くのは、build player の結果を変えないため。
    $list = Join-Path $project 'Assets\Settings\EditorBuildSettings.asset'
    Copy-Item (Join-Path $PSScriptRoot 'Data\EditorBuildSettings\known.asset') $list
    Start-Player 'build-scenes' @('--project-dir', "`"$project`"") (Join-Path $BinDir 'Runtime.exe') -Data ''
    # GraphicsContext::Create が出す行。このときには、一覧の監視が始まっている。
    Wait-PlayerLog 'build-scenes' 'シェーダのフォルダ: '
    Assert-LineCount 'build-scenes' (Get-PlayerLog 'build-scenes') '（全 5 行、オン 4 行）' 1
    # エディタの起動は、プロジェクトの設定から、配ったゲームと同じフォルダを決める。
    $dataPath = Get-LoggedPath 'build-scenes' (Get-PlayerLog 'build-scenes') $CHOSEN_DATA_PATH
    if ($dataPath -cne $playerDataPath) { throw "build-scenes: 保存のフォルダが配ったゲームと違う: $dataPath と $playerDataPath" }
    $rows = (Get-Content $list -Raw) -replace '(?m)^  - enabled: 1\n    path: "Assets/Scenes/last scene\.scene"\n    guid: \w+\n', ''
    Set-Content -Path "$list.tmp" -Encoding utf8NoBOM -NoNewline -Value $rows
    Move-Item -Force "$list.tmp" $list
    Wait-PlayerLog 'build-scenes' '（全 4 行、オン 3 行）'
    Invoke-Cli projectsettings set productName '変更後' | Out-Null
    Wait-PlayerLog 'build-scenes' '/AppData/LocalLow/確認会社/変更後'
    $process.Refresh()
    $window = $process.MainWindowHandle
    if ($window -eq [IntPtr]::Zero) { throw 'build-scenes: Runtime.exe の窓が見つからない' }
    [SDEngineCheck.PlayerWindow]::PostMessageW($window, $WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
    if (-not $process.WaitForExit($TIMEOUT_SECONDS * 1000)) { throw "build-scenes: 窓を閉じても、$TIMEOUT_SECONDS 秒で終わらない" }
    if ($process.ExitCode -ne 0) {
        throw "build-scenes: 終了コードが $($process.ExitCode)（最後の行: $((Get-PlayerLog 'build-scenes' | Select-Object -Last 5) -join ' / ')）"
    }
    $createdDataFolders = @($realDataFolders | Where-Object { $_ -notin $existingDataFolders -and (Test-Path -LiteralPath $_) })
    if ($createdDataFolders.Count -gt 0) { throw "利用者の本物の保存のフォルダを作った: $($createdDataFolders -join ', ')" }
    Write-Output 'Player build OK'
}
catch {
    Write-Output "Player build FAIL: $_"
    # 失敗した行を、あとから調べられるようにする。
    Write-Output $_.ScriptStackTrace
    exit 1
}
finally {
    if ($process -and -not $process.HasExited) {
        $process.Kill()
        $process.WaitForExit()
    }
    Remove-Item -Recurse -Force $root -ErrorAction SilentlyContinue
}

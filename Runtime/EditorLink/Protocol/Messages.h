#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Assert.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/MessageRegistry.h"
#include "RenderPipeline/Debug/DrawMode.h"

namespace SDEngine::EditorLink
{
    // 接続のメッセージ。型名は C# に生成される record の名前と同じ。
    // 整数は型情報が int32 だけなので、seq と frameIndex は int32 に収まる範囲で使う。

    struct Hello
    {
        static constexpr std::string_view TYPE_NAME = "Hello";

        std::string protocol_hash;
        std::string schema_hash;
        std::string build;
        int32_t pid = 0;
        std::string session;
        std::string phase = "initializing";
    };

    struct HelloAck
    {
        static constexpr std::string_view TYPE_NAME = "HelloAck";
    };

    // Busy は作らない。2 本目の接続は HelloReject を送らずに閉じる。
    enum class HelloRejectCode : int32_t
    {
        ProtocolMismatch,
        SchemaMismatch,
        BadSession,
    };

    struct HelloReject
    {
        static constexpr std::string_view TYPE_NAME = "HelloReject";

        HelloRejectCode code = HelloRejectCode::ProtocolMismatch;
        std::string message;
    };

    // 初期化の進捗（起動のとき）。エディタは、これが来るたびに「進捗が止まった」の待ちを延ばす。
    // stage は段階の名前（Device、Shaders、Assets など）。percent は 0〜100、分からないときは負の値。
    struct InitProgress
    {
        static constexpr std::string_view TYPE_NAME = "InitProgress";

        std::string stage;
        int32_t percent = -1;
    };

    // 初期化が終わった。--null-render のときは adapter が空で、debug_layer は false になる。
    struct RuntimeReady
    {
        static constexpr std::string_view TYPE_NAME = "RuntimeReady";

        std::string adapter;
        std::string dxr_tier;
        bool debug_layer = false;
        std::string agility_sdk;
    };

    struct Heartbeat
    {
        static constexpr std::string_view TYPE_NAME = "Heartbeat";

        int32_t n = 0;
        // ランタイムだけが入れる。
        int32_t frame_index = 0;
        std::string play_state;
        int32_t epoch = 0;
        int32_t last_applied_seq = 0;
        int32_t queue_depth = 0;
        // 長い処理の予告（待ってほしいミリ秒）。0 は予告なし。
        int32_t busy = 0;
    };

    struct Bye
    {
        static constexpr std::string_view TYPE_NAME = "Bye";
    };

    struct Shutdown
    {
        static constexpr std::string_view TYPE_NAME = "Shutdown";

        std::string reason;
    };

    // ギズモのツールの状態（制御のコマンド。最新が勝つので seq は付けない）。
    // ランタイムは受け取ると、ギズモの種類、基準点、座標系を切り替える。
    enum class GizmoTool : int32_t
    {
        Hand,
        Move,
        Rotate,
        Scale,
    };

    enum class GizmoPivot : int32_t
    {
        Pivot,
        Center,
    };

    enum class GizmoSpace : int32_t
    {
        Global,
        Local,
    };

    struct SetTool
    {
        static constexpr std::string_view TYPE_NAME = "SetTool";

        GizmoTool tool = GizmoTool::Move;
        GizmoPivot pivot = GizmoPivot::Pivot;
        GizmoSpace space = GizmoSpace::Global;
    };

    // ---- ドキュメントの命令（epoch と seq は Envelope が持つ。通し番号と ack は全体送り直しと同期の確認が使う）----
    // エンティティは、エディタが発番した GUID（ハイフンなし小文字 32 桁の文字列）で指す。
    // 「親が無い（根）」は、空の文字列で書く。

    struct CreateEntity
    {
        static constexpr std::string_view TYPE_NAME = "CreateEntity";

        std::string guid;
        std::string parent;
        // 兄弟の中の位置（数より大きいときは末尾）。
        int32_t index = 0;
        // コンポーネントの型名から、そのコンポーネントの値（型情報の JSON のオブジェクト）へのオブジェクト。EntityInfo
        // を含む。
        nlohmann::json components = nlohmann::json::object();
    };

    // 子孫も消える。
    struct DestroyEntity
    {
        static constexpr std::string_view TYPE_NAME = "DestroyEntity";

        std::string guid;
    };

    struct Reparent
    {
        static constexpr std::string_view TYPE_NAME = "Reparent";

        std::string guid;
        std::string parent;
        int32_t index = 0;
    };

    struct AddComponent
    {
        static constexpr std::string_view TYPE_NAME = "AddComponent";

        std::string guid;
        std::string component;
        // 書いていないフィールドは、型情報の既定値。
        nlohmann::json data = nlohmann::json::object();
    };

    struct RemoveComponent
    {
        static constexpr std::string_view TYPE_NAME = "RemoveComponent";

        std::string guid;
        std::string component;
    };

    struct SetFields
    {
        static constexpr std::string_view TYPE_NAME = "SetFields";

        std::string guid;
        std::string component;
        // フィールド名、または経路（"a.b"、"a[2]"、配列の添字は ".2" でも書ける）から、値の JSON へのオブジェクト。
        nlohmann::json fields = nlohmann::json::object();
    };

    // Batch の 1 つ分の命令。type は命令の型名（Batch は入れ子にできない）、body はその命令の本文。
    struct BatchItem
    {
        std::string type;
        nlohmann::json body = nlohmann::json::object();
    };

    // 上のどれかの並び。1 つの seq。並びの順に反映する。
    struct Batch
    {
        static constexpr std::string_view TYPE_NAME = "Batch";

        std::vector<BatchItem> commands;
    };

    // 実行中だけのエンティティへの編集。ドキュメントの命令ではなく、seq は無い。当てられないときは捨てる。
    struct EditPlayEntity
    {
        static constexpr std::string_view TYPE_NAME = "EditPlayEntity";

        // SetFields、AddComponent、RemoveComponent だけ。
        std::vector<BatchItem> commands;
    };

    // ---- 制御のコマンド（seq 無し。最新が勝つ）----

    // 選択（Scene View のアウトライン用）。ドキュメントの命令ではなく、digest の対象外。
    struct SetSelection
    {
        static constexpr std::string_view TYPE_NAME = "SetSelection";

        std::vector<std::string> ids;
        std::string primary;
    };

    // 再生の状態（最新が勝つので seq は付けない）。state は "stopped" / "playing" /
    // "paused"。 step_frame は、state が "paused" のときだけ意味がある（真なら 1 フレームだけ進めて、Paused に戻る）。
    struct SetPlayState
    {
        static constexpr std::string_view TYPE_NAME = "SetPlayState";

        std::string state = "stopped";
        bool step_frame = false;
    };

    // 編集中のシーンのパス（制御のコマンド。seq は付けない）。停止から再生にする SetPlayState の直前に送る。
    // ランタイムは、このシーンを読み直すときに、ファイルではなく、再生を始めたときの中身を使う。
    struct SetPlayScene
    {
        static constexpr std::string_view TYPE_NAME = "SetPlayScene";

        // プロジェクトの根からの / 区切り。保存していないシーンは空。
        std::string path;
    };

    // Time Scale（制御のコマンドなので最新が勝ち、seq は付けない）。システムに渡す経過時間全体に掛ける。
    // 0〜4 への丸めはエディタが行い、ランタイムは受け取った値をそのまま使う。
    struct SetTimeScale
    {
        static constexpr std::string_view TYPE_NAME = "SetTimeScale";

        float time_scale = 1.0f;
    };

    // ---- イベント（ランタイムからエディタへ）----

    // 再生の状態が変わった（SetPlayState を受けて反映した）。state は SetPlayState と同じ文字列。
    struct PlayStateChanged
    {
        static constexpr std::string_view TYPE_NAME = "PlayStateChanged";

        std::string state = "stopped";
        int32_t frame_index = 0;
    };

    // level は "Trace"、"Debug"、"Info"、"Warning"、"Error" など。time は UTC のミリ秒（Unix 時刻）。
    // シェーダのコンパイルエラーは category = "Shader" にして、asset に GUID を入れる。
    struct LogEntryMessage
    {
        std::string level;
        int64_t time = 0;
        std::string category;
        std::string message;
        std::string file;
        int32_t line = 0;
        std::string asset;
    };

    struct LogBatch
    {
        static constexpr std::string_view TYPE_NAME = "LogBatch";

        std::vector<LogEntryMessage> entries;
    };

    // gpu_ms は、測っていないとき負の値。
    struct Stats
    {
        static constexpr std::string_view TYPE_NAME = "Stats";

        float fps = 0.0f;
        float cpu_ms = 0.0f;
        float gpu_ms = -1.0f;
        bool debug_layer_enabled = false;
        int32_t debug_layer_error_count = 0;
        int32_t debug_layer_warning_count = 0;
    };

    // ランタイムのシステムが再生中に変えた値 1 つ（エディタは Inspector の表示だけに使う）。
    struct PlayValueEntry
    {
        std::string entity;
        std::string component;
        std::string field;
        nlohmann::json value;
    };

    // 再生中に変わった値を 0.1 秒ごとにまとめて送る。
    struct PlayValues
    {
        static constexpr std::string_view TYPE_NAME = "PlayValues";

        std::vector<PlayValueEntry> values;
    };

    // 実行中のシーンの 1 つの見出し。
    struct PlaySceneItem
    {
        // SceneInfo::handle。DontDestroyOnLoad は -1。
        int32_t handle = 0;
        // 保存していないシーンは空。
        std::string name;
        bool is_loaded = true;
        // 今のシーンか。
        bool is_active = false;
    };

    // 実行中のエンティティ 1 つ。
    struct PlayEntityItem
    {
        std::string id;
        // 根は空。
        std::string parent;
        // 兄弟の中の位置。根は、見出しの順に並べた全部の根の中の位置。
        int32_t index = 0;
        // 見出しの handle。
        int32_t scene = 0;
        std::string name;
        bool is_active = true;
        // EntityInfo を除く、保存するコンポーネントの型名。
        std::vector<std::string> components;
    };

    // 実行中の木の、変わった分。停止中は送らない。
    struct PlayHierarchy
    {
        static constexpr std::string_view TYPE_NAME = "PlayHierarchy";

        // 真なら、前の木を捨てて作り直す。分けたときは、最初の 1 つだけが真。
        bool reset = false;
        // 真なら、続きのメッセージがある。受ける側は、最後の 1 つを受けてから、まとめて反映する。
        bool more = false;
        // いつも全部の見出し。
        std::vector<PlaySceneItem> scenes;
        // 消えたエンティティ。子孫は書かない。
        std::vector<std::string> removed;
        // 増えたものと、変わったもの。親が先、兄弟は位置の順。
        std::vector<PlayEntityItem> entities;
    };

    // 選んだエンティティの祖先 1 つの、Inspector の計算に要る型だけの値。
    struct PlayEntityAncestor
    {
        std::string entity;
        nlohmann::json components = nlohmann::json::object();
    };

    // 再生中に 1 つだけ選んだエンティティの、いまのコンポーネントと値。停止中は送らない。
    struct PlayEntityValues
    {
        static constexpr std::string_view TYPE_NAME = "PlayEntityValues";

        std::string entity;
        // 型名から、シーンに保存する形の値。いつも全部を入れる。EntityInfo も入る。
        nlohmann::json components = nlohmann::json::object();
        // 直接の親から根まで。根を選んだときは空。
        std::vector<PlayEntityAncestor> ancestors;
    };

    // 1 つだけ選んだ UI の Rect Transform の、並べる部品が決めた値と親の大きさ。停止中も送る。
    // エディタは、Inspector の表示と、四角を保つ編集の計算だけに使う。
    struct UiDrivenRect
    {
        static constexpr std::string_view TYPE_NAME = "UiDrivenRect";

        std::string entity;
        Vector2 anchored_position;
        Vector2 size_delta;
        Vector2 parent_size;
    };

    // ギズモのドラッグ中のエンティティの、その時点のローカル Transform（絶対値。差分にしない）。
    struct GizmoEntityState
    {
        std::string guid;
        Vector3 local_position;
        Quaternion local_rotation;
        Vector3 local_scale{1.0f, 1.0f, 1.0f};
    };

    // UI のつまみのドラッグ中の、その時点の Rect Transform（絶対値）。Pivot はドラッグで変わらないので入れない。
    struct GizmoRectState
    {
        std::string guid;
        Vector2 anchor_min;
        Vector2 anchor_max;
        Vector2 anchored_position;
        Vector2 size_delta;
    };

    // session は、ランタイムが採番する整数（接続の中で一意）。
    // UI のつまみのドラッグでは、entities を空にして rects に入れる。
    struct GizmoBegin
    {
        static constexpr std::string_view TYPE_NAME = "GizmoBegin";

        int32_t session = 0;
        GizmoTool tool = GizmoTool::Move;
        GizmoSpace space = GizmoSpace::Global;
        std::vector<GizmoEntityState> entities;
        std::vector<GizmoRectState> rects;
    };

    struct GizmoUpdate
    {
        static constexpr std::string_view TYPE_NAME = "GizmoUpdate";

        int32_t session = 0;
        std::vector<GizmoEntityState> entities;
        std::vector<GizmoRectState> rects;
    };

    struct GizmoEnd
    {
        static constexpr std::string_view TYPE_NAME = "GizmoEnd";

        int32_t session = 0;
        std::vector<GizmoEntityState> entities;
        std::vector<GizmoRectState> rects;
    };

    struct GizmoCancel
    {
        static constexpr std::string_view TYPE_NAME = "GizmoCancel";

        int32_t session = 0;
    };

    // ---- 問い合わせ（エディタからランタイムへ）と応答 ----

    enum class PickMode : int32_t
    {
        Entity,
        Depth,
    };

    // x と y は、ビューの物理ピクセル。
    struct PickAt
    {
        static constexpr std::string_view TYPE_NAME = "PickAt";

        int32_t view_id = 0;
        int32_t x = 0;
        int32_t y = 0;
        PickMode mode = PickMode::Entity;
    };

    // 当たらなかったときは hit = false で、guid は空。
    struct PickAtResult
    {
        static constexpr std::string_view TYPE_NAME = "PickAtResult";

        bool hit = false;
        std::string guid;
        Vector3 position;
        Vector3 normal;
    };

    // モデル（glTF）のノード構成を問い合わせる。guid はモデルのアセットの
    // GUID。ランタイムが元ファイル を読んで答える。エンティティの GUID は、エディタが発番する（応答には無い）。
    struct QueryNodeTree
    {
        static constexpr std::string_view TYPE_NAME = "QueryNodeTree";

        std::string guid;
    };

    // found が false のときは、error に理由（GUID の表に無い、読めない、など）を入れ、配列は空。
    // nodes: ノードの並び。1 つは { index, name, parent（根は -1）, mesh（無ければ -1）, skin（無ければ -1）,
    // translation（3）, rotation（クォータニオン x, y, z, w）, scale（3）
    // }。座標は左手系。親は子より前に並ぶとは限らない。 meshes: メッシュの並び。1 つは { index, name,
    // materials（プリミティブごとのマテリアルの番号。無ければ -1） }。 materials: マテリアルの並び。1 つは { index,
    // name }。 skins: skin の並び。1 つは { joints（ノードの番号の並び。JOINTS の番号の順） }。
    struct QueryNodeTreeResult
    {
        static constexpr std::string_view TYPE_NAME = "QueryNodeTreeResult";

        bool found = false;
        std::string error;
        nlohmann::json nodes = nlohmann::json::array();
        nlohmann::json meshes = nlohmann::json::array();
        nlohmann::json materials = nlohmann::json::array();
        nlohmann::json skins = nlohmann::json::array();
    };

    // エディタの Mute Audio。シーンの音の大きさを 0 にする。位置は進む。試し聞きには効かない。
    struct SetAudioMute
    {
        static constexpr std::string_view TYPE_NAME = "SetAudioMute";

        bool muted = false;
    };

    // 音のアセットの長さ、周波数、チャンネル数、波形の点を問い合わせる。guid は音のアセットの GUID。
    // 読み終わるまで、応答は遅れる。
    struct QueryAudioClip
    {
        static constexpr std::string_view TYPE_NAME = "QueryAudioClip";

        std::string guid;
    };

    // found が false のときは、error に理由を入れ、peaks は空、ほかの数は 0。
    // peaks は 256 個。音を 256 の区間に分けた、区間ごとの絶対値の最大（0〜1）。
    struct QueryAudioClipResult
    {
        static constexpr std::string_view TYPE_NAME = "QueryAudioClipResult";

        bool found = false;
        std::string error;
        float length_seconds = 0.0f;
        int32_t frequency = 0;
        int32_t channel_count = 0;
        std::vector<float> peaks;
    };

    // 音を 1 つ試し聞きする。前の試し聞きは止める。preview_id は、エディタが開始のたびに変える番号。
    struct PlayAudioPreview
    {
        static constexpr std::string_view TYPE_NAME = "PlayAudioPreview";

        std::string guid;
        int32_t preview_id = 0;
    };

    struct StopAudioPreview
    {
        static constexpr std::string_view TYPE_NAME = "StopAudioPreview";
    };

    // エディタの Clear All PlayerPrefs。値をメモリーとファイルから消す。
    struct ClearPlayerPrefs
    {
        static constexpr std::string_view TYPE_NAME = "ClearPlayerPrefs";
    };

    // 試し聞きが鳴り終わったか、始められなかった（error に理由）。StopAudioPreview と、次の PlayAudioPreview で
    // 止めたときは送らない。
    struct AudioPreviewEnded
    {
        static constexpr std::string_view TYPE_NAME = "AudioPreviewEnded";

        int32_t preview_id = 0;
        std::string error;
    };

    // エディタからランタイムへ。鳴っている大きさを送る Audio Mixer。空なら止める。前の購読は、置き換える。
    struct SubscribeAudioMeters
    {
        static constexpr std::string_view TYPE_NAME = "SubscribeAudioMeters";

        // .mixer の GUID。
        std::string guid;
    };

    // ランタイムからエディタへ。0.1 秒に 1 回まで。file_ids と peaks は、同じ並び。
    // その Audio Mixer を使っていなければ、空の並びを 1 回だけ送る。
    struct AudioMeters
    {
        static constexpr std::string_view TYPE_NAME = "AudioMeters";

        std::string guid;
        std::vector<int64_t> file_ids;
        // 前に送ってからの、グループを出た波形の絶対値の最大。1 が 0 dB。
        std::vector<float> peaks;
    };

    // エディタからランタイムへ。停止中に選んだ Particle System の試し再生を操作する。
    struct ControlParticlePreview
    {
        static constexpr std::string_view TYPE_NAME = "ControlParticlePreview";

        // "play"、"pause"、"restart"、"stop"。
        std::string action;
    };

    // エディタからランタイムへ。試し再生の速さ。ランタイムが 0〜100 に収める。
    struct SetParticlePreviewSpeed
    {
        static constexpr std::string_view TYPE_NAME = "SetParticlePreviewSpeed";

        float speed = 1.0f;
    };

    // ランタイムからエディタへ。is_active、play_state、speed が変わったらすぐ、時刻だけなら 0.1 秒に 1 回まで。
    struct ParticlePreviewState
    {
        static constexpr std::string_view TYPE_NAME = "ParticlePreviewState";

        // 選んだ組があるか。偽なら、エディタは窓を消す。
        bool is_active = false;
        // "stopped"、"playing"、"paused"。
        std::string play_state = "stopped";
        // 組を始めてから進めた秒数。速さを掛けたあとの値。
        float time = 0.0f;
        float speed = 1.0f;
    };

    // エディタからランタイムへ。再生中の状態を送る Animator のエンティティ。空なら止める。前の購読は、置き換える。
    struct SubscribeAnimatorState
    {
        static constexpr std::string_view TYPE_NAME = "SubscribeAnimatorState";

        // エンティティの GUID。
        std::string entity;
    };

    // Animator のパラメータ 1 つの、今の値。
    struct AnimatorParameterEntry
    {
        std::string name;
        // Float と Int は数、Bool と Trigger は真偽。有限でない Float は null。
        nlohmann::json value;

        bool operator==(const AnimatorParameterEntry&) const = default;
    };

    // ランタイムからエディタへ。0.1 秒に 1 回まで。前と同じ値なら送らない。
    // 状態と遷移は、.controller の中の fileID で指す。Controller が動いていなければ、状態 0、controller 空、
    // parameters 空を 1 回だけ送る。
    struct AnimatorStateChanged
    {
        static constexpr std::string_view TYPE_NAME = "AnimatorStateChanged";

        std::string entity;
        // 動いている Controller の GUID（32 桁）。
        std::string controller;
        int64_t current_state = 0;
        // 1 周が 1。
        float current_progress = 0.0f;
        // 遷移の途中でなければ 0。
        int64_t next_state = 0;
        float next_progress = 0.0f;
        // 途中の遷移。無いときと、CrossFade で始めた遷移では 0。
        int64_t transition = 0;
        // 行き先を混ぜる割合。0〜1。
        float weight = 0.0f;
        std::vector<AnimatorParameterEntry> parameters;

        bool operator==(const AnimatorStateChanged&) const = default;
    };

    // エディタからランタイムへ。再生中の Animator のパラメータを書く。停止中は何もしない。
    struct SetAnimatorParameter
    {
        static constexpr std::string_view TYPE_NAME = "SetAnimatorParameter";

        std::string entity;
        std::string name;
        // Float は数、Int は整数の形の数、Bool と Trigger は真偽。Trigger の偽は、下げる。
        nlohmann::json value;
    };

    // ランタイムのワールドの要約か、特定のエンティティの全コンポーネントの値を返す（テストと診断用）。
    // guid が空ならエンティティ数（entityCount）、そうでなければ、そのエンティティの全コンポーネントを components
    // に入れる。
    struct DumpWorld
    {
        static constexpr std::string_view TYPE_NAME = "DumpWorld";

        std::string guid;
    };

    // found は、guid を指定したときにそのエンティティがあったか（空のときは true）。
    struct DumpWorldResult
    {
        static constexpr std::string_view TYPE_NAME = "DumpWorldResult";

        bool found = false;
        int32_t entity_count = 0;
        // コンポーネントの型名から値へのオブジェクト。guid が空のときは空。
        nlohmann::json components = nlohmann::json::object();
    };

    // 次のフレームを PNG に書く。ランタイムが描いた絵を取り出す、テスト用の問い合わせ。
    // view_id は描くビュー（Scene View の接続まで、ランタイムの窓 1 つだけなので 0）。path は書く PNG の絶対パス。
    // editor_overlay が false なら、ギズモ、グリッド、Stats などエディタ用の表示を消して書く（ランタイムは、その
    // フレームだけ、エディタ用の表示を描かない）。settle_frames は、書くフレームの前に描くフレームの数（0 なら次の
    // フレームを書く）。時間でなくフレームの数で待つと、時間方向にためる描画（TAA、GI、露出）の絵が、毎回同じになる。
    // 応答は CaptureFrameResult。
    struct CaptureFrame
    {
        static constexpr std::string_view TYPE_NAME = "CaptureFrame";

        int32_t view_id = 0;
        std::string path;
        bool editor_overlay = false;
        int32_t settle_frames = 0;
    };

    // written が false のときは、error に理由（日本語）。width と height は、書いた絵の大きさ（物理ピクセル）。
    struct CaptureFrameResult
    {
        static constexpr std::string_view TYPE_NAME = "CaptureFrameResult";

        bool written = false;
        int32_t width = 0;
        int32_t height = 0;
        std::string error;
    };

    // ---- PIX のキャプチャ ----

    // 次のフレームを PIX でキャプチャする（Rendering Debugger の上の行の Capture (PIX)）。ファイルは、ランタイムが
    // Build/Captures/ に日時の名前で書く。結果は PixCaptured。
    struct CapturePix
    {
        static constexpr std::string_view TYPE_NAME = "CapturePix";
    };

    // PIX のキャプチャが使えるか。ランタイムが RuntimeReady のあとに 1 回送る。--pix で起動していて、
    // WinPixGpuCapturer.dll を読み込めたときだけ true。
    struct PixStatus
    {
        static constexpr std::string_view TYPE_NAME = "PixStatus";

        bool available = false;
    };

    // キャプチャを書き終えた、または失敗した。ok が true のとき path は書いた .wpix の絶対パス。false のとき error
    // に理由（日本語）。
    struct PixCaptured
    {
        static constexpr std::string_view TYPE_NAME = "PixCaptured";

        bool ok = false;
        std::string path;
        std::string error;
    };

    // ---- Rendering Debugger ----
    // パネルの定義と値は、実行時に形が決まるので JSON のまま運ぶ。

    // 全パネルの定義を取る。応答は DebugGetPanelsResult。
    struct DebugGetPanels
    {
        static constexpr std::string_view TYPE_NAME = "DebugGetPanels";
    };

    // definitions は、パネルの定義の配列（Core の WriteDebugPanelDefinitions の形）。revision は定義の版。
    struct DebugGetPanelsResult
    {
        static constexpr std::string_view TYPE_NAME = "DebugGetPanelsResult";

        int32_t revision = 0;
        nlohmann::json definitions = nlohmann::json::array();
    };

    // 定義が変わった。エディタは DebugGetPanels で取り直す。
    struct DebugPanelsChanged
    {
        static constexpr std::string_view TYPE_NAME = "DebugPanelsChanged";

        int32_t revision = 0;
    };

    // 購読したパネルの今の値。values は、パネルの名前から「ウィジェットの名前から値へのオブジェクト」へのオブジェクト。
    struct DebugValues
    {
        static constexpr std::string_view TYPE_NAME = "DebugValues";

        int32_t revision = 0;
        nlohmann::json values = nlohmann::json::object();
    };

    // 見えているパネルの名前の並びと、更新の Hz。並びが空なら止まる。hz が 0 以下なら既定（5 Hz）。10 Hz まで。
    struct DebugSubscribe
    {
        static constexpr std::string_view TYPE_NAME = "DebugSubscribe";

        std::vector<std::string> panels;
        int32_t hz = 0;
    };

    // ウィジェットの値を変える。revision が今の定義の版と違えば、ランタイムは StaleRevision を返す。
    struct DebugSetWidget
    {
        static constexpr std::string_view TYPE_NAME = "DebugSetWidget";

        std::string panel;
        std::string widget;
        int32_t revision = 0;
        nlohmann::json value;
    };

    // ボタンを押す。revision の扱いは DebugSetWidget と同じ。
    struct DebugInvoke
    {
        static constexpr std::string_view TYPE_NAME = "DebugInvoke";

        std::string panel;
        std::string widget;
        int32_t revision = 0;
    };

    // DebugSetWidget か DebugInvoke の revision が古かった。revision は今の版。エディタは定義を取り直す。
    struct StaleRevision
    {
        static constexpr std::string_view TYPE_NAME = "StaleRevision";

        int32_t revision = 0;
    };

    // Render Graph のグラフの情報。本文は RenderGraph の ToJson と同じ passes、resources、accesses の
    // 3 つの配列。グラフの構成が変わったときと、SetRenderGraphLive で Paused にしたときに送る。
    struct RenderGraphSnapshot
    {
        static constexpr std::string_view TYPE_NAME = "RenderGraphSnapshot";

        nlohmann::json passes = nlohmann::json::array();
        nlohmann::json resources = nlohmann::json::array();
        nlohmann::json accesses = nlohmann::json::array();
    };

    // Render Graph Viewer の Live / Paused。live が false の間は、構成が変わっても送らない。false にしたとき
    // と、true に戻したときに、そのときのグラフの情報を 1 回送る。
    struct SetRenderGraphLive
    {
        static constexpr std::string_view TYPE_NAME = "SetRenderGraphLive";

        bool live = true;
    };

    // ---- Scene View の埋め込み ----
    // 大きさは、すべて物理ピクセル。view_id は、Scene View が 0（ほかのビューは、足す要件が決める）。

    inline constexpr int32_t SCENE_VIEW_ID = 0;
    inline constexpr int32_t GAME_VIEW_ID = 1;

    // クリック選択の結果。Scene View の子ウィンドウの左クリック（Alt なし）で、クリックした画素の
    // エンティティ（ID バッファ。アイコンを含む）を知らせる。何も無い画素は guid が null。ctrl と shift
    // は、押した時点の 修飾キー。x と y は、クリックした画素（スワップチェーンの物理ピクセル。左上が原点）。
    // 何も無い画素でも送る（GI パネルの選んだ画素に使う。D-EDT-40）。
    struct Picked
    {
        static constexpr std::string_view TYPE_NAME = "Picked";

        int32_t view_id = SCENE_VIEW_ID;
        // GUID の文字列。何も無い画素は null（JSON の null。nlohmann::json の既定値）。
        nlohmann::json guid;
        bool ctrl = false;
        bool shift = false;
        int32_t x = 0;
        int32_t y = 0;
    };

    // エディタの入れ物の子ウィンドウとして、ランタイムの描画先を作る。parent_hwnd は HWND の値。
    // 0 は単独のウィンドウ（--no-embed）なので、エディタは送らない。
    struct ViewAttach
    {
        static constexpr std::string_view TYPE_NAME = "ViewAttach";

        int32_t view_id = SCENE_VIEW_ID;
        int64_t parent_hwnd = 0;
        int32_t width = 0;
        int32_t height = 0;
        int32_t dpi = 96;
        // ビューの種類。"scene"（省略時）か "game"。
        std::string kind = "scene";
    };

    // 最新の大きさだけを、フレームの先頭で使う。
    struct ViewResize
    {
        static constexpr std::string_view TYPE_NAME = "ViewResize";

        int32_t view_id = SCENE_VIEW_ID;
        int32_t width = 0;
        int32_t height = 0;
        int32_t dpi = 96;
    };

    struct ViewDetach
    {
        static constexpr std::string_view TYPE_NAME = "ViewDetach";

        int32_t view_id = SCENE_VIEW_ID;
    };

    struct ViewReady
    {
        static constexpr std::string_view TYPE_NAME = "ViewReady";

        int32_t view_id = SCENE_VIEW_ID;
        int32_t width = 0;
        int32_t height = 0;
    };

    // 親が先に消えた、または Present が失敗した。reason は "ParentLost" か "PresentFailed"。
    struct ViewLost
    {
        static constexpr std::string_view TYPE_NAME = "ViewLost";

        int32_t view_id = SCENE_VIEW_ID;
        std::string reason;
    };

    // 子ウィンドウがクリックかキーを受けた（focused が true）か、フォーカスを失った。
    struct ViewFocus
    {
        static constexpr std::string_view TYPE_NAME = "ViewFocus";

        int32_t view_id = SCENE_VIEW_ID;
        bool focused = false;
    };

    // 子ウィンドウが受けたショートカット。chord は "Ctrl+Z" の形（今は Ctrl+Z だけ。ショートカットが増えると広がる）。
    struct Shortcut
    {
        static constexpr std::string_view TYPE_NAME = "Shortcut";

        int32_t view_id = SCENE_VIEW_ID;
        std::string chord;
    };

    // Project からドロップされたアセット。guid は 32 桁の小文字（ハイフンなし）、x と y は子ウィンドウの画素の座標。
    struct DropOnView
    {
        static constexpr std::string_view TYPE_NAME = "DropOnView";

        int32_t view_id = SCENE_VIEW_ID;
        std::string guid;
        int32_t x = 0;
        int32_t y = 0;
    };

    struct QueryView
    {
        static constexpr std::string_view TYPE_NAME = "QueryView";

        int32_t view_id = SCENE_VIEW_ID;
    };

    // スワップチェーンの物理ピクセルの大きさ。つながっていないときは attached が false で、大きさは 0。
    struct QueryViewResult
    {
        static constexpr std::string_view TYPE_NAME = "QueryViewResult";

        int32_t view_id = SCENE_VIEW_ID;
        bool attached = false;
        int32_t width = 0;
        int32_t height = 0;
    };

    // ---- Scene View のカメラ ----

    // InjectInput の 1 件（Core/Input.h の InputEvent と同じ中身）。key は Windows の仮想キーコード。x と y
    // は子ウィンドウの画素。 wheel は 1 目盛りを 1 とする。advance は、seconds
    // だけカメラの時間を進める（テストが、フレームの時間に頼らず、 移動量を決めるため）。
    enum class InputEventKind : int32_t
    {
        KeyDown,
        KeyUp,
        MouseDown,
        MouseUp,
        MouseMove,
        MouseWheel,
        Reset,
        Advance,
    };

    enum class InputMouseButton : int32_t
    {
        Left,
        Right,
        Middle,
    };

    struct InputEventMessage
    {
        InputEventKind kind = InputEventKind::Reset;
        InputMouseButton button = InputMouseButton::Left;
        int32_t key = 0;
        float x = 0.0f;
        float y = 0.0f;
        float wheel = 0.0f;
        float seconds = 0.0f;
        bool ctrl = false;
        bool shift = false;
        bool alt = false;
    };

    // テストだけの命令（--test-mode で起動したランタイムだけが受け付ける）。Win32
    // の入力と同じ道（InputQueue）に入れる。
    struct InjectInput
    {
        static constexpr std::string_view TYPE_NAME = "InjectInput";

        int32_t view_id = SCENE_VIEW_ID;
        std::vector<InputEventMessage> events;
    };

    // グリッドスナップの刻み（Ctrl を押しながらのギズモのドラッグ）。
    // move はメートル、rotate は度、scale は拡大の倍率の刻み。
    struct ViewSnap
    {
        float move = 0.25f;
        float rotate = 15.0f;
        float scale = 0.1f;
    };

    // Gizmos メニューの表示の切り替え。既定はすべてオン（Unity と同じ。Volume の項目もある）。
    struct ViewGizmos
    {
        bool grid = true;
        bool icons = true;
        bool volume = true;
    };

    // Game View の解像度。幅と高さが 0 なら Panel（パネルの大きさ）。
    struct ViewResolution
    {
        int32_t width = 0;
        int32_t height = 0;
    };

    // 描画モードとデバッグ表示。値は RenderPipeline の DrawMode と DebugViewMode（通信にそのまま載せる）。
    struct RenderMode
    {
        RenderPipeline::DrawMode draw_mode = RenderPipeline::DrawMode::Shaded;
        RenderPipeline::DebugViewMode debug_view_mode = RenderPipeline::DebugViewMode::None;
    };

    // ビューの表示の設定（制御のコマンド。seq 無し）。エディタの SceneViewOptions が、いつも今の値をすべて載せて送る。
    // 受けた側は、本文の値でそのビューの設定を丸ごと置き換える。
    struct SetViewOptions
    {
        static constexpr std::string_view TYPE_NAME = "SetViewOptions";

        int32_t view_id = SCENE_VIEW_ID;
        float camera_speed = 5.0f;
        ViewSnap snap;
        ViewGizmos gizmos;
        RenderMode render_mode;
        // Game View と Scene View の Stats。
        bool show_stats = false;
        // Game View の設定。aspect は "free"、"16:9"、"16:10"、"4:3"。resolution の 0 は Panel。
        std::string aspect = "free";
        ViewResolution resolution;
    };

    // メインカメラの名前（無ければ空）と、UI を置く画面の大きさ（px）。変わったときだけ送る。
    // 名前は Game View の Camera 欄、大きさは Rect Transform の編集が親の四角を求めるのに使う。
    struct GameViewState
    {
        static constexpr std::string_view TYPE_NAME = "GameViewState";

        int32_t view_id = GAME_VIEW_ID;
        std::string main_camera_name;
        int32_t screen_width = 0;
        int32_t screen_height = 0;
    };

    // ゲーム画面に重ねる Rendering Debugger を出すか隠す。Game View だけが受ける（ほかの view_id は
    // 無視する）。状態は保存しない。
    struct DebugSetOverlay
    {
        static constexpr std::string_view TYPE_NAME = "DebugSetOverlay";

        int32_t view_id = GAME_VIEW_ID;
        bool visible = false;
    };

    // オーバーレイの表示が Ctrl+Backspace か DebugSetOverlay で変わった。
    struct DebugOverlayChanged
    {
        static constexpr std::string_view TYPE_NAME = "DebugOverlayChanged";

        int32_t view_id = GAME_VIEW_ID;
        bool visible = false;
    };

    // ランタイムの描画モードとデバッグ表示が、SetViewOptions 以外（Rendering Debugger のパネル）で変わったときに送る。
    // エディタは受けた値で選択を直し、SetViewOptions を送り返さない。
    struct RenderModeChanged
    {
        static constexpr std::string_view TYPE_NAME = "RenderModeChanged";

        int32_t view_id = SCENE_VIEW_ID;
        RenderMode render_mode;
    };

    // 選択物の AABB の中心を注視点にする（F キー）。
    struct FocusSelection
    {
        static constexpr std::string_view TYPE_NAME = "FocusSelection";

        int32_t view_id = SCENE_VIEW_ID;
    };

    // ランタイムの Scene View のカメラをこの値にする。position はカメラの位置、rotation は向き、distance は
    // 位置から注視点までの距離（注視点は position + 前方 *
    // distance。再起動のあとも、Alt+左ドラッグの回転の中心を同じにするため）。
    struct SetViewCamera
    {
        static constexpr std::string_view TYPE_NAME = "SetViewCamera";

        int32_t view_id = SCENE_VIEW_ID;
        Vector3 position;
        Quaternion rotation;
        float speed = 5.0f;
        float distance = 10.0f;
    };

    // カメラが動いているあいだ 10 Hz まで、止まったら最後の値を送る。pivot は注視点、distance は注視点までの距離。
    struct ViewCamera
    {
        static constexpr std::string_view TYPE_NAME = "ViewCamera";

        int32_t view_id = SCENE_VIEW_ID;
        Vector3 pivot;
        Quaternion rotation;
        float distance = 10.0f;
        float speed = 5.0f;
    };

    struct QueryViewCamera
    {
        static constexpr std::string_view TYPE_NAME = "QueryViewCamera";

        int32_t view_id = SCENE_VIEW_ID;
    };

    // 位置、向き、速度。pivot と distance も返す。yaw と pitch は度。
    struct QueryViewCameraResult
    {
        static constexpr std::string_view TYPE_NAME = "QueryViewCameraResult";

        int32_t view_id = SCENE_VIEW_ID;
        Vector3 position;
        Quaternion rotation;
        float speed = 5.0f;
        Vector3 pivot;
        float distance = 10.0f;
        float yaw = 0.0f;
        float pitch = 0.0f;
    };

    // ギズモの軸の画面上の位置の問い合わせ。
    struct QueryGizmo
    {
        static constexpr std::string_view TYPE_NAME = "QueryGizmo";

        int32_t view_id = SCENE_VIEW_ID;
    };

    // 座標は、ビューの物理ピクセル（左上が原点）。center はギズモの中心、x_axis、y_axis、z_axis は、各軸のつかめる位置
    // （軸の先に近い、軸の上の点）。ギズモが出ていないとき（選択が無い、Hand ツール、カメラの後ろ）は visible が
    // false。
    struct QueryGizmoResult
    {
        static constexpr std::string_view TYPE_NAME = "QueryGizmoResult";

        int32_t view_id = SCENE_VIEW_ID;
        bool visible = false;
        Vector2 center;
        Vector2 x_axis;
        Vector2 y_axis;
        Vector2 z_axis;
    };

    // ---- 全体送り直しと同期の確認 ----
    // epoch は、全体送り直しのたびに 1 つ増える。SyncBegin の epoch が新しい世代を始める。
    // この 4 つ（SyncBegin、SyncDoc、SyncChunk、SyncEnd）は Envelope の seq を持たない。

    // 全体送り直しのきっかけ。
    enum class SyncReason : int32_t
    {
        Connect,
        DigestMismatch,
        Rejected,
        SeqGap,
        AckStall,
        PlayStop,
        SceneOpen,
        SchemaReload,
        Manual,
        DocumentReload,
    };

    struct SyncBegin
    {
        static constexpr std::string_view TYPE_NAME = "SyncBegin";

        int32_t epoch = 0;
        SyncReason reason = SyncReason::Connect;
        // 送るエンティティの数。SyncEnd と同じ値で、ステージングの前に大きさを知らせる。
        int32_t entity_count = 0;
    };

    // 参照されているドキュメント（VolumeProfile、Material）を、ファイルと同じ YAML の文字列で運ぶ。
    // エンティティより先に送る。kind は "VolumeProfile" など。
    struct SyncDoc
    {
        static constexpr std::string_view TYPE_NAME = "SyncDoc";

        int32_t epoch = 0;
        std::string guid;
        std::string kind;
        std::string yaml;
    };

    // ドキュメント（Material）の値 1 つの変更（epoch と seq を持つドキュメントの命令）。
    // path は .mat の中の経路（"m_SavedProperties.m_Floats._Metallic"、"m_SavedProperties.m_Colors._BaseColor"、
    // "m_SavedProperties.m_TexEnvs._BaseMap"）。value は、Floats が数、Colors が [r, g, b, a]、TexEnvs が
    // {"guid": 32 桁の 16 進, "fileID": 数}。保存していない編集を、ファイルを書く前に描画へ見せる。
    struct DocPatch
    {
        static constexpr std::string_view TYPE_NAME = "DocPatch";

        std::string guid;
        std::string path;
        nlohmann::json value;
    };

    // ドキュメント（Material）の全体の置き換え（ドキュメントの命令）。body はファイルと同じ YAML。
    // 複数の値が一度に変わる Undo、Redo、シェーダの切り替えで使う。kind は "Material"。
    struct DocSet
    {
        static constexpr std::string_view TYPE_NAME = "DocSet";

        std::string guid;
        std::string kind;
        std::string body;
    };

    // シーンのファイルと同じ YAML の文字列を、ドキュメントの切れ目で分けた一片。index の順に
    // つなぐと、シーンの YAML の全体になる（親が子より先）。暫定値（案）256 KiB 程度で分ける。
    struct SyncChunk
    {
        static constexpr std::string_view TYPE_NAME = "SyncChunk";

        int32_t epoch = 0;
        int32_t index = 0;
        std::string yaml;
    };

    // digest は、uint64 のビット列を int64 にしたもの。
    struct SyncEnd
    {
        static constexpr std::string_view TYPE_NAME = "SyncEnd";

        int32_t epoch = 0;
        int32_t entity_count = 0;
        int64_t digest = 0;
    };

    struct SyncApplied
    {
        static constexpr std::string_view TYPE_NAME = "SyncApplied";

        int32_t epoch = 0;
    };

    enum class SyncFailCode : int32_t
    {
        CountMismatch,
        DigestMismatch,
        BadEntity,
        BadDoc,
    };

    struct SyncFailed
    {
        static constexpr std::string_view TYPE_NAME = "SyncFailed";

        int32_t epoch = 0;
        SyncFailCode code = SyncFailCode::BadEntity;
        std::string detail;
    };

    // 反映できなかった命令のコード（ack の rejected）。Scene::SceneError と同じ名前。
    enum class RejectCode : int32_t
    {
        UnknownEntity,
        UnknownComponent,
        UnknownField,
        BadValue,
        DuplicateGuid,
        HierarchyCycle,
        UnknownType,
        EpochStale,
        Internal,
    };

    struct RejectedCommand
    {
        int32_t seq = 0;
        RejectCode code = RejectCode::Internal;
    };

    // 反映したフレームごとに最大 1 回。applied は反映した最後の seq（受信しただけでは返さない）。
    struct Ack
    {
        static constexpr std::string_view TYPE_NAME = "Ack";

        int32_t epoch = 0;
        int32_t applied = 0;
        std::vector<RejectedCommand> rejected;
        int32_t frame_index = 0;
    };

    // ランタイムが監視しているソースのアセット（テクスチャなど）を読み直し、GPU のリソースを差し替え終えたときに送る。
    // guid は 32 桁の小文字の 16 進数、kind は "Texture" などのアセットの種類。
    struct AssetReloaded
    {
        static constexpr std::string_view TYPE_NAME = "AssetReloaded";

        std::string guid;
        std::string kind;
    };

    enum class ResyncReason : int32_t
    {
        SeqGap,
        Rejected,
        EpochStale,
        InternalError,
    };

    struct NeedResync
    {
        static constexpr std::string_view TYPE_NAME = "NeedResync";

        int32_t epoch = 0;
        ResyncReason reason = ResyncReason::SeqGap;
    };

    // seq の位置（その seq まで反映した時点）の digest を確かめる。ドキュメントの命令の並びの中に置く。
    // seq は本文の値で、Envelope の seq は持たない。
    struct DigestCheck
    {
        static constexpr std::string_view TYPE_NAME = "DigestCheck";

        int32_t epoch = 0;
        int32_t seq = 0;
        int32_t entity_count = 0;
        int64_t digest = 0;
    };

    // match が偽のとき、entity_count と digest はランタイム側の値。
    struct DigestResult
    {
        static constexpr std::string_view TYPE_NAME = "DigestResult";

        int32_t epoch = 0;
        int32_t seq = 0;
        bool match = true;
        int32_t entity_count = 0;
        int64_t digest = 0;
    };

    template <typename T>
    concept Message = requires {
        { T::TYPE_NAME } -> std::convertible_to<std::string_view>;
    } && std::default_initializable<T>;

    namespace Detail
    {
        [[nodiscard]] nlohmann::json WriteMessageBody(const MessageInfo& info, const void* message);

        // 本文に無いフィールドは、メッセージの既定値のまま。未知のフィールドは無視する。
        // 失敗したときは、message の一部だけが書き換わることがある。
        [[nodiscard]] Result<void, EnvelopeError> ReadMessageBody(const MessageInfo& info, const nlohmann::json& body,
                                                                  void* message);
    }

    // 登録されていないメッセージはバグとして止める（登録は SDENGINE_MESSAGE）。
    template <typename T>
        requires Message<T>
    [[nodiscard]] Envelope MakeEnvelope(const T& message)
    {
        const auto info = MessageRegistry::Get().Find(T::TYPE_NAME);
        Check(info.has_value(), "登録されていないメッセージを Envelope にしようとした");
        Envelope envelope;
        envelope.kind = info->get().kind;
        envelope.type = std::string(T::TYPE_NAME);
        envelope.body = Detail::WriteMessageBody(info->get(), &message);
        return envelope;
    }

    template <typename T>
        requires Message<T>
    [[nodiscard]] Result<T, EnvelopeError> ReadMessage(const Envelope& envelope)
    {
        if (envelope.type != T::TYPE_NAME)
        {
            return std::unexpected(EnvelopeError::WrongType);
        }
        const auto info = MessageRegistry::Get().Find(T::TYPE_NAME);
        Check(info.has_value(), "登録されていないメッセージを読もうとした");
        T message;
        if (const auto result = Detail::ReadMessageBody(info->get(), envelope.body, &message); !result)
        {
            return std::unexpected(result.error());
        }
        return message;
    }
}

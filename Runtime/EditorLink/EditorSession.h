#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "Core/Result.h"
#include "Core/Log.h"
#include "EditorLink/LogForwarder.h"
#include "EditorLink/Net/TcpConnection.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/SceneCommandApplier.h"
#include "Scene/SceneError.h"

namespace SDEngine::Scene
{
    class Scene;
    class SceneManager;
    class GameClock;
    class PlayController;
    enum class PlayState : uint8_t;
}

namespace SDEngine::EditorLink
{
    class SyncReceiver;

    struct Endpoint
    {
        std::string host;
        uint16_t port = 0;
    };

    // "127.0.0.1:<port>" の形（Runtime.exe の --editor の値）。ほかの形は nullopt。
    [[nodiscard]] std::optional<Endpoint> ParseEndpoint(std::string_view text);

    // 接続の最初に送る Hello を作る。protocolHash と schemaHash は、自分の登録内容から求める
    // （--emit-protocol が書く protocol.json と schema.json の値と同じ）。
    // build は表示だけで、エディタは比べない。
    [[nodiscard]] Hello BuildHello(std::string_view session, int32_t pid);

    // HelloReject を受けたときの終了コード（Runtime.exe の 1 は FAIL）。
    inline constexpr int32_t HELLO_REJECT_EXIT_CODE = 1;

    // SetPlayState を PlayController に反映する。state が読めない文字列のときは何もせず false。
    // step_frame は、state が "paused" のときだけ受ける。
    [[nodiscard]] bool ApplySetPlayState(Scene::PlayController& controller, const SetPlayState& message);

    // SetTimeScale を GameClock に反映する。範囲は丸めず、受け取った値をそのまま使う
    // （丸めはエディタが行う）。有限でない値（NaN、無限大）は、システムの時間を壊すので何もせず false。
    [[nodiscard]] bool ApplySetTimeScale(Scene::GameClock& clock, const SetTimeScale& message);

    // PlayState の、メッセージの文字列（"stopped" / "playing" / "paused"）。
    [[nodiscard]] std::string_view ToMessageString(Scene::PlayState state);

    // ProcessCommands の結果。
    struct CommandSummary
    {
        // 受け取ったメッセージの数（HelloReject を含む）。
        uint32_t received = 0;
        // Scene に反映できたドキュメントの命令の数。
        uint32_t applied = 0;
        // 反映できなかった命令のコード（届いた順）。ack が rejected にする。
        std::vector<Scene::SceneError> rejected;
    };

    // エディタとの接続と受信キューを持ち、フレームの先頭で受けたメッセージを処理する入口。
    // 起動の順序は、Connect → SendHello → SendInitProgress（段階ごと）→ SendRuntimeReady。
    // そのあとの AssetTableSet、ViewAttach、全体送りは、エディタから届く（それぞれを足す要件）。
    class EditorSession
    {
      public:
        // 作ったときから、書いたログ（AddLogSink）をためる。HelloAck を受けるまでは送らない。
        ~EditorSession();
        EditorSession(const EditorSession&) = delete;
        EditorSession& operator=(const EditorSession&) = delete;

        [[nodiscard]] static Result<std::unique_ptr<EditorSession>> Connect(const Endpoint& endpoint,
                                                                            TcpConnectionLimits limits = {});

        // つながるまで、最長 retry_for のあいだ interval おきに再試行する（Runtime.exe の --connect-retry）。
        // retry_for が 0 のときは 1 回だけ試す。最後の失敗の理由を返す。
        [[nodiscard]] static Result<std::unique_ptr<EditorSession>> ConnectWithRetry(
            const Endpoint& endpoint, std::chrono::milliseconds retry_for,
            std::chrono::milliseconds interval = std::chrono::milliseconds(100), TcpConnectionLimits limits = {});

        [[nodiscard]] Result<void, SendError> Send(const Envelope& envelope);

        // 起動の順序のメッセージ（ランタイムからエディタへ）。
        [[nodiscard]] Result<void, SendError> SendHello(const Hello& message);
        [[nodiscard]] Result<void, SendError> SendInitProgress(const InitProgress& message);
        [[nodiscard]] Result<void, SendError> SendRuntimeReady(const RuntimeReady& message);

        // 再生の状態の持ち主を渡す。渡した後は、ProcessCommands が SetPlayState を PlayController に反映し、
        // PlayStateChanged を返す。渡さないあいだは、SetPlayState も other に回る。呼ぶ側が持ち続ける。
        void SetPlayController(Scene::PlayController* controller);

        // シーンの切り替えの持ち主を渡す。渡した後は、SyncReceiver を使う ProcessCommands が、SetPlayScene のパスを
        // 再生を始めるシーンとして渡す。渡さないあいだは、SetPlayScene も other に回る。呼ぶ側が持ち続ける。
        void SetSceneManager(Scene::SceneManager* manager);

        // Time Scale の持ち主を渡す。渡した後は、ProcessCommands が SetTimeScale を GameClock に反映する
        // （ProcessCommands はフレームの先頭で呼ぶので、そのフレームから効く）。渡さないあいだは、
        // SetTimeScale も other に回る。呼ぶ側が持ち続ける。
        void SetGameClock(Scene::GameClock* clock);

        // false にすると、HelloReject を受けても終了を求めない（接続だけ閉じて待つ。--no-exit-on-disconnect）。
        // 初めは true。
        void SetExitOnReject(bool value);

        // メインスレッドのフレームの先頭で呼ぶ。受信キューのメッセージを、届いた順に handler へ渡す。
        // 壊れた JSON を受けたら、例外にせずログを書いて接続を閉じ、残りは捨てる（毎フレームのループで投げない）。
        // handler に渡した数を返す。
        uint32_t ProcessReceived(const std::function<void(const Envelope&)>& handler);

        // メインスレッドのフレームの先頭で呼ぶ。受信キューのメッセージを届いた順に処理する。
        // ドキュメントの命令は SceneCommandApplier で scene に反映し、DumpWorld の問い合わせには答える。
        // それ以外のメッセージ（制御のコマンド、ほかの問い合わせ）は other に渡す。
        // scene は、呼ぶ側がその時の Scene を渡す（全体送り直しが Scene を持ち替えるため、持ち続けない）。
        // 命令を処理する所は例外を捕まえる境目。
        CommandSummary ProcessCommands(Scene::Scene& scene, const std::function<void(const Envelope&)>& other = {});

        // ProcessCommands の、同期の受け手（SyncReceiver）を使う版。ドキュメントの命令、全体送り直し、
        // digest の確認は receiver に渡して、最後にまとめて反映する（ApplyFrame）。返事（Ack、SyncApplied、
        // DigestResult など）はここで送る。DumpWorld の問い合わせは、反映のあとのワールドで答える。
        // EditPlayEntity も、反映のあとに当てる。そのとき停止していたら捨てる。
        // 反映で Scene が入れ替わることがあるので、呼んだあとは、持ってきた Scene& を使わず、receiver.GetScene()
        // を引き直す。 返す CommandSummary は received だけを入れる（反映の数と rejected は Ack で返る）。
        CommandSummary ProcessCommands(SyncReceiver& receiver, int32_t frame_index,
                                       const std::function<void(const Envelope&)>& other = {});

        // ランタイムからエディタへのイベントと応答を送る窓口。
        [[nodiscard]] Result<void, SendError> SendLogBatch(const LogBatch& message);
        [[nodiscard]] Result<void, SendError> SendStats(const Stats& message);
        // 読み直したアセットの GPU のリソースを差し替え終えたときに送る。
        [[nodiscard]] Result<void, SendError> SendAssetReloaded(const AssetReloaded& message);
        [[nodiscard]] Result<void, SendError> SendGameViewState(const GameViewState& message);
        [[nodiscard]] Result<void, SendError> SendGizmoBegin(const GizmoBegin& message);
        [[nodiscard]] Result<void, SendError> SendGizmoUpdate(const GizmoUpdate& message);
        [[nodiscard]] Result<void, SendError> SendGizmoEnd(const GizmoEnd& message);
        [[nodiscard]] Result<void, SendError> SendGizmoCancel(const GizmoCancel& message);
        // corr は、問い合わせの Envelope の corr。
        [[nodiscard]] Result<void, SendError> SendPickResult(std::optional<int64_t> corr, const PickAtResult& message);

        // メインスレッドのフレームの先頭で、ProcessCommands（受信の処理）のあとに呼ぶ。
        // ためたログを LogForwarder から取り出し、空でなければ LogBatch で送る。10 Hz まで、1 回に 256 件まで。
        // あふれて捨てた分は「N 件省略」の 1 件にして先頭に入れる。HelloAck を受けるまでは送らない。
        // 送る数（省略の 1 件を含む）を返す。送信はキューに積むだけで、実際に送るのは専用
        // のネットワークスレッド。
        uint32_t PumpLogs(std::chrono::steady_clock::time_point now);

        // 作ってある JSON を、そのまま送る（StatsSender が、確保せずに書いた文字列を送るために使う）。
        [[nodiscard]] Result<void, SendError> SendJson(std::string_view json);

        [[nodiscard]] bool IsConnected() const;

        // 心拍を始める。専用のスレッドが、interval おきに Heartbeat
        // を送る。 メインスレッドが止まっていても送るので、エディタは「心拍が途絶えた（応答なし）」と「心拍は来るが
        // frameIndex が 進まない（メインループの停止）」を見分けられる。RuntimeReady を送ったあとで呼ぶ。2
        // 回目以降は何もしない。
        void StartHeartbeat(std::chrono::milliseconds interval = std::chrono::milliseconds(1000));

        // 心拍に載せるメインループのフレーム番号。メインスレッドが毎フレーム呼ぶ。
        void SetHeartbeatFrameIndex(int32_t frame_index);

        // 長い処理（シェーダのコンパイルなど）の予告。待ってほしいミリ秒を入れる。0
        // は予告なし、負の値は長さ不明（エディタの既定で待つ）。
        void SetHeartbeatBusy(int32_t busy_milliseconds);

        // HelloReject を受けたら、終了コードが入る。main が見て、後片付けをしてその終了コードで終わる。
        // 何も無ければ nullopt。
        [[nodiscard]] std::optional<int32_t> GetExitRequest() const;

      private:
        explicit EditorSession(std::unique_ptr<TcpConnection> connection);

        void HandleHelloReject(const Envelope& envelope);
        void AnswerDumpWorld(Scene::Scene& scene, const Envelope& envelope);
        void HandleEditPlayEntity(Scene::Scene& scene, const Envelope& envelope);
        void HandleSetPlayState(const Envelope& envelope);
        void HandleSetTimeScale(const Envelope& envelope);
        void HandleSetPlayScene(const Envelope& envelope);

        std::unique_ptr<TcpConnection> connection;
        LogForwarder log_forwarder;
        LogSinkHandle log_sink_handle = 0;
        SceneCommandApplier applier;
        std::optional<int32_t> exit_request;
        bool exit_on_reject = true;
        Scene::PlayController* play_controller = nullptr;
        Scene::GameClock* game_clock = nullptr;
        Scene::SceneManager* scene_manager = nullptr;
        std::atomic<int32_t> heartbeat_frame_index{0};
        std::atomic<int32_t> heartbeat_busy{0};
        // 一番最後に置く（先に止めてから、connection などを壊す）。
        std::jthread heartbeat_thread;
    };
}

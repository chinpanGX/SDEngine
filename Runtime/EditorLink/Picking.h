#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "Core/Guid.h"
#include "Core/Input.h"
#include "Core/Math.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    enum class PickRequestKind : uint8_t
    {
        // 子ウィンドウの左クリック。結果は、イベント Picked で送る。
        Click,
        // 問い合わせ PickAt（mode = entity）。結果は、応答 PickAtResult で返す。
        Query,
        // 問い合わせ PickAt（mode = depth）。深度バッファの 1 画素を読み戻し、面のワールドの位置にして、
        // 応答 PickAtResult で返す。
        Depth,
    };

    // 深度から位置を戻すために、深度を描いたときのカメラと画面の大きさ。Reverse-Z。
    struct DepthPickContext
    {
        Float3 eye = {0, 0, 0};
        // カメラの回転（クォータニオン x, y, z, w。回転していないとき +Z を向く）。
        Float4 rotation = {0, 0, 0, 1};
        // 縦の画角（ラジアン）。
        float fov_y = 1.0471976f;
        float near_plane = 0.1f;
        float far_plane = 1000.0f;
        uint32_t width = 0;
        uint32_t height = 0;
        // 何も無い画素に返す位置までの、カメラからの距離（Scene View の注視点までの距離）。
        float pivot_distance = 10.0f;
    };

    // 深度から戻した面の位置。hit = false のときの position は、その画素を通る光線の上の、カメラから pivot_distance の
    // 点（何も無い所に置くときの位置）。normal は求めない（0）。
    struct DepthPickResult
    {
        bool hit = false;
        Float3 position = {0, 0, 0};
        Float3 normal = {0, 0, 0};
    };

    // ID バッファの 1 画素を読み戻す頼み。
    struct PickRequest
    {
        // TakePending が付ける番号（Complete と Cancel で、頼みを指す）。
        uint64_t id = 0;
        PickRequestKind kind = PickRequestKind::Click;
        // 描画先の画素（左上が原点）。
        int32_t x = 0;
        int32_t y = 0;
        // 押した時点の修飾キー（Click のとき）。
        bool ctrl = false;
        bool shift = false;
        // PickAt の corr（Query のとき）。
        std::optional<int64_t> corr;
    };

    // クリック選択。子ウィンドウの左クリックと、問い合わせ PickAt を、ID バッファの読み戻しの頼みにし、
    // 結果（エンティティの番号）を GUID に直して、Picked か PickAtResult で送る。GPU は使わない（読み戻しは、描く側が
    // TakePending の頼みを受けて行い、結果を Complete で返す）。メインスレッドで使う。
    //
    // クリック: 左ボタンを押して（Alt なし。Alt+左ドラッグはカメラの回転）、ほとんど動かさずに離したとき。修飾キー
    // （Ctrl、Shift）は押した時点のもの。ほかのボタンを押す、Reset が来るとその押下は捨てる。
    // 頼みは、同じ種類で未処理のものがあれば、古いほうを捨てて最新だけ残す（PickAt の注。ドラッグ中の連続問い合わせの
    // 渋滞を避ける。捨てた PickAt に応答は返さない）。
    class Picking
    {
      public:
        using SendFunction = std::function<void(const Envelope&)>;
        // ID バッファの番号から GUID を引く。scene_id は、ID バッファを描いたシーンの ID（Scene::GetId）。今のシーンと
        // 違うとき（読み戻しのあいだにシーンが入れ替わった）は、番号が別のエンティティを指すので nullopt にする。
        // 0、削除済み、世代が違う番号も nullopt（Scene::FindEntityByPickId）。
        using ResolveFunction = std::function<std::optional<Guid>(uint64_t scene_id, uint32_t entity_index)>;

        // 左ボタンを離した位置が、押した位置からこの画素数以内なら、クリックとする。
        static constexpr float CLICK_TOLERANCE_PIXELS = 4.0f;

        // ビューの画素にある UI（無ければ nullopt）。UI は ID バッファに描かないので、CPU で先に調べる。
        // 空なら、UI を調べない。
        using PickUiFunction = std::function<std::optional<Guid>(int32_t x, int32_t y)>;

        Picking(SendFunction send, ResolveFunction resolve, PickUiFunction pick_ui = {});

        // 入力 1 件（InputQueue から取り出したもの）。クリックを見つけたら、頼みをためる。
        void HandleInput(const InputEvent& event);

        // PickAt なら処理して true（頼みをためる。ビューが Scene View
        // でないときは、当たらなかったとして、すぐ応答する）。 ほかは何もせず false。
        bool HandleMessage(const Envelope& envelope);

        // 頼みがあるか。
        [[nodiscard]] bool HasPending() const noexcept;

        // たまった頼みを 1 つ取り出す（クリックを先に）。取り出した頼みは、Complete か Cancel で閉じるまで、結果待ち。
        [[nodiscard]] std::optional<PickRequest> TakePending();

        // 読み戻した番号を渡す（0 は何も無い）。scene_id は、ID バッファを描いたシーンの ID。Click は Picked、Query は
        // PickAtResult を送る。
        void Complete(uint64_t request_id, uint32_t entity_index, uint64_t scene_id);

        // 深度を読み戻した結果（Depth の頼み）。depth は Reverse-Z の値（near が 1、far が 0、何も描いていないのが
        // 0）。 面の位置を求めて PickAtResult で返す（ResolveDepthPick）。
        void CompleteDepth(uint64_t request_id, float depth, const DepthPickContext& context);

        // 画素 (x, y)（左上が原点。画素の中心を通る光線）の深度から、ワールドの位置を戻す。depth が 0 以下か 1
        // より大きい （何も描いていない）、画面の大きさが 0 のときは、hit = false。
        [[nodiscard]] static DepthPickResult ResolveDepthPick(int32_t x, int32_t y, float depth,
                                                              const DepthPickContext& context);

        // 読み戻せなかった。Click は何も送らず捨て、Query と Depth は当たらなかったとして応答する。
        void Cancel(uint64_t request_id);

        // 結果待ちの頼みの数。
        [[nodiscard]] uint32_t GetInFlightCount() const noexcept
        {
            return static_cast<uint32_t>(this->in_flight.size());
        }

      private:
        void Emit(const Envelope& envelope) const;
        void SendQueryResult(const PickRequest& request, const std::optional<Guid>& guid) const;
        void SendPicked(const PickRequest& request, const std::optional<Guid>& guid) const;

        SendFunction send;
        ResolveFunction resolve;
        PickUiFunction pick_ui;

        struct Press
        {
            float x = 0.0f;
            float y = 0.0f;
            bool ctrl = false;
            bool shift = false;
        };
        std::optional<Press> press;
        std::optional<PickRequest> pending_click;
        std::optional<PickRequest> pending_query;
        std::optional<PickRequest> pending_depth;
        std::vector<PickRequest> in_flight;
        uint64_t next_id = 1;
    };
}

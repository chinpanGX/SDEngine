#include "pch.h"
#include "Asset/Font/GlyphSdf.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <format>
#include <functional>
#include <limits>
#include <new>
#include <span>
#include <utility>

#include <d2d1.h>

#include "Asset/Font/DirectWriteInternal.h"
#include "Core/Log.h"
#include "Core/TerminateHandler.h"

namespace SDEngine::Asset
{
    namespace
    {
        // 曲線を直線にしたときに許すずれ（テクセル）。8 ビットの 1 段（約 0.06 テクセル）より小さくする。
        constexpr double FLATTEN_TOLERANCE = 0.05;
        constexpr double MAX_CURVE_STEPS = 64.0;
        // これより近い点は、同じ点として扱う（テクセル）。
        constexpr double TOUCH_TOLERANCE = 0.0001;
        // 線分の両側を調べる点を、線分から離す量（テクセル）。TOUCH_TOLERANCE の 10 倍にして、
        // ほぼ重なる線分を 1 本の縁として扱う。
        constexpr double SIDE_OFFSET = 0.001;
        // 丸めの誤差で、画像が 1 テクセル増えるのを防ぐ。
        constexpr double SIZE_ROUNDING = 0.001;

        struct Point
        {
            double x = 0.0;
            double y = 0.0;
        };

        struct Segment
        {
            Point a;
            Point b;
        };

        struct Crossing
        {
            double x = 0.0;
            int32_t direction = 0;
        };

        // DirectWrite から輪郭を受け取る。スタックに置くので、参照は数えない。
        class OutlineSink final : public ID2D1SimplifiedGeometrySink
        {
          public:
            IFACEMETHODIMP QueryInterface(REFIID iid, void** object) override
            {
                if (iid == __uuidof(IUnknown) || iid == __uuidof(ID2D1SimplifiedGeometrySink))
                {
                    *object = this;
                    return S_OK;
                }
                *object = nullptr;
                return E_NOINTERFACE;
            }

            IFACEMETHODIMP_(ULONG) AddRef() override
            {
                return 1;
            }

            IFACEMETHODIMP_(ULONG) Release() override
            {
                return 1;
            }

            IFACEMETHODIMP_(void) SetFillMode(D2D1_FILL_MODE) override
            {
            }

            IFACEMETHODIMP_(void) SetSegmentFlags(D2D1_PATH_SEGMENT) override
            {
            }

            IFACEMETHODIMP_(void) BeginFigure(D2D1_POINT_2F start, D2D1_FIGURE_BEGIN) noexcept override
            {
                this->Guard([this, start] {
                    this->outline.contours.emplace_back();
                    this->Push(start);
                });
            }

            IFACEMETHODIMP_(void) AddLines(const D2D1_POINT_2F* points, UINT32 count) noexcept override
            {
                this->Guard([this, points, count] {
                    for (UINT32 i = 0; i < count; ++i)
                    {
                        this->Push(points[i]);
                    }
                });
            }

            IFACEMETHODIMP_(void) AddBeziers(const D2D1_BEZIER_SEGMENT* beziers, UINT32 count) noexcept override
            {
                this->Guard([this, beziers, count] {
                    for (UINT32 i = 0; i < count; ++i)
                    {
                        this->PushBezier(beziers[i]);
                    }
                });
            }

            IFACEMETHODIMP_(void) EndFigure(D2D1_FIGURE_END) override
            {
            }

            IFACEMETHODIMP Close() override
            {
                return S_OK;
            }

            [[nodiscard]] bool HasFailed() const noexcept
            {
                return this->failed;
            }

            [[nodiscard]] GlyphOutline Take() noexcept
            {
                return std::move(this->outline);
            }

          private:
            // DirectWrite の中を例外が通り抜けないよう、ここで止める。
            // メモリ不足は回復できないので投げ直す。呼ぶ側の受け口が noexcept なので、DirectWrite
            // の中を通らずに終わる。
            template <typename Function> void Guard(Function&& function)
            {
                try
                {
                    if (!this->failed)
                    {
                        function();
                    }
                }
                catch (const std::bad_alloc&)
                {
                    throw;
                }
                catch (...)
                {
                    LogError("Asset",
                             std::format("字の輪郭を受け取れない: {}", DescribeException(std::current_exception())));
                    this->failed = true;
                }
            }

            // DirectWrite は Y が下なので、符号を逆にして覚える。
            void Push(D2D1_POINT_2F point)
            {
                if (this->outline.contours.empty())
                {
                    return;
                }
                this->outline.contours.back().push_back({point.x, -point.y});
                this->current = point;
            }

            void PushBezier(const D2D1_BEZIER_SEGMENT& bezier)
            {
                const D2D1_POINT_2F p0 = this->current;
                const D2D1_POINT_2F p1 = bezier.point1;
                const D2D1_POINT_2F p2 = bezier.point2;
                const D2D1_POINT_2F p3 = bezier.point3;
                // 制御点の 2 次の差が、直線からのずれの上限を決める。
                const double bend = std::max(std::hypot(p0.x - 2.0 * p1.x + p2.x, p0.y - 2.0 * p1.y + p2.y),
                                             std::hypot(p1.x - 2.0 * p2.x + p3.x, p1.y - 2.0 * p2.y + p3.y)) *
                                    GlyphSdf::TEXELS_PER_EM;
                const double wanted = std::ceil(std::sqrt(0.75 * bend / FLATTEN_TOLERANCE));
                const int32_t steps = static_cast<int32_t>(std::clamp(wanted, 1.0, MAX_CURVE_STEPS));
                for (int32_t i = 1; i <= steps; ++i)
                {
                    const double t = static_cast<double>(i) / steps;
                    const double s = 1.0 - t;
                    const double w0 = s * s * s;
                    const double w1 = 3.0 * s * s * t;
                    const double w2 = 3.0 * s * t * t;
                    const double w3 = t * t * t;
                    this->outline.contours.back().push_back(
                        {static_cast<float>(w0 * p0.x + w1 * p1.x + w2 * p2.x + w3 * p3.x),
                         -static_cast<float>(w0 * p0.y + w1 * p1.y + w2 * p2.y + w3 * p3.y)});
                }
                this->current = p3;
            }

            GlyphOutline outline;
            D2D1_POINT_2F current = {};
            bool failed = false;
        };

        [[nodiscard]] double Cross(Point a, Point b) noexcept
        {
            return a.x * b.y - a.y * b.x;
        }

        // 点から右へ伸ばした線と、線分の交わりを向きつきで数える。
        // 端点を 2 回数えないよう、線分の Y の範囲は下の端だけを含める。
        [[nodiscard]] int32_t GetWinding(std::span<const Segment> segments, Point point) noexcept
        {
            int32_t winding = 0;
            for (const Segment& segment : segments)
            {
                const bool up = segment.a.y <= point.y && point.y < segment.b.y;
                const bool down = segment.b.y <= point.y && point.y < segment.a.y;
                if (!up && !down)
                {
                    continue;
                }
                const double ratio = (point.y - segment.a.y) / (segment.b.y - segment.a.y);
                if (segment.a.x + ratio * (segment.b.x - segment.a.x) > point.x)
                {
                    winding += up ? 1 : -1;
                }
            }
            return winding;
        }

        // 線分 segment を分ける位置（0 から 1）を cuts に集める。
        void CollectCuts(std::span<const Segment> segments, uint32_t index, double length, std::vector<double>& cuts)
        {
            const Segment& segment = segments[index];
            const Point direction = {segment.b.x - segment.a.x, segment.b.y - segment.a.y};
            cuts.clear();
            cuts.push_back(0.0);
            cuts.push_back(1.0);
            const uint32_t segment_count = static_cast<uint32_t>(segments.size());
            for (uint32_t other_index = 0; other_index < segment_count; ++other_index)
            {
                if (other_index == index)
                {
                    continue;
                }
                const Segment& other = segments[other_index];
                const Point other_direction = {other.b.x - other.a.x, other.b.y - other.a.y};
                const double denominator = Cross(direction, other_direction);
                if (denominator != 0.0)
                {
                    const Point offset = {other.a.x - segment.a.x, other.a.y - segment.a.y};
                    const double t = Cross(offset, other_direction) / denominator;
                    const double u = Cross(offset, direction) / denominator;
                    if (t > 0.0 && t < 1.0 && u >= 0.0 && u <= 1.0)
                    {
                        cuts.push_back(t);
                    }
                }
                // 平行で重なる線分と、端点だけが触れる線分は、交点が求まらない。相手の端点で分ける。
                for (const Point end : {other.a, other.b})
                {
                    const double t =
                        ((end.x - segment.a.x) * direction.x + (end.y - segment.a.y) * direction.y) / (length * length);
                    if (t <= 0.0 || t >= 1.0)
                    {
                        continue;
                    }
                    const double distance =
                        std::hypot(segment.a.x + direction.x * t - end.x, segment.a.y + direction.y * t - end.y);
                    if (distance <= TOUCH_TOLERANCE)
                    {
                        cuts.push_back(t);
                    }
                }
            }
            std::ranges::sort(cuts);
        }

        // 重なった輪郭の内側の線を消す。残すのは、片側が内で、もう片側が外の線分だけ。
        // 消さないと、重なりの中に偽の縁ができる。
        [[nodiscard]] std::vector<Segment> RemoveInnerEdges(std::span<const Segment> segments)
        {
            std::vector<Segment> edges;
            std::vector<double> cuts;
            const uint32_t segment_count = static_cast<uint32_t>(segments.size());
            for (uint32_t index = 0; index < segment_count; ++index)
            {
                const Segment& segment = segments[index];
                const Point direction = {segment.b.x - segment.a.x, segment.b.y - segment.a.y};
                const double length = std::hypot(direction.x, direction.y);
                if (length <= TOUCH_TOLERANCE)
                {
                    continue;
                }
                CollectCuts(segments, index, length, cuts);
                const Point normal = {-direction.y / length * SIDE_OFFSET, direction.x / length * SIDE_OFFSET};
                const uint32_t cut_count = static_cast<uint32_t>(cuts.size());
                for (uint32_t i = 0; i + 1 < cut_count; ++i)
                {
                    const double begin = cuts[i];
                    const double end = cuts[i + 1];
                    if ((end - begin) * length <= TOUCH_TOLERANCE)
                    {
                        continue;
                    }
                    const double middle = (begin + end) * 0.5;
                    const Point center = {segment.a.x + direction.x * middle, segment.a.y + direction.y * middle};
                    const bool left = GetWinding(segments, {center.x + normal.x, center.y + normal.y}) != 0;
                    const bool right = GetWinding(segments, {center.x - normal.x, center.y - normal.y}) != 0;
                    if (left != right)
                    {
                        edges.push_back({{segment.a.x + direction.x * begin, segment.a.y + direction.y * begin},
                                         {segment.a.x + direction.x * end, segment.a.y + direction.y * end}});
                    }
                }
            }
            return edges;
        }

        [[nodiscard]] double GetSquaredDistance(const Segment& segment, Point point) noexcept
        {
            const Point direction = {segment.b.x - segment.a.x, segment.b.y - segment.a.y};
            const Point offset = {point.x - segment.a.x, point.y - segment.a.y};
            const double t = std::clamp((offset.x * direction.x + offset.y * direction.y) /
                                            (direction.x * direction.x + direction.y * direction.y),
                                        0.0, 1.0);
            const double x = offset.x - direction.x * t;
            const double y = offset.y - direction.y * t;
            return x * x + y * y;
        }

        // 画像の 1 行を埋める。point_y は、その行のテクセルの中心。
        void FillRow(std::span<const Segment> segments, std::span<const Segment> edges, double point_y,
                     std::vector<Crossing>& crossings, std::span<uint8_t> row)
        {
            crossings.clear();
            for (const Segment& segment : segments)
            {
                const bool up = segment.a.y <= point_y && point_y < segment.b.y;
                const bool down = segment.b.y <= point_y && point_y < segment.a.y;
                if (up || down)
                {
                    const double ratio = (point_y - segment.a.y) / (segment.b.y - segment.a.y);
                    crossings.push_back({segment.a.x + ratio * (segment.b.x - segment.a.x), up ? 1 : -1});
                }
            }
            constexpr double RANGE = 2.0 * GlyphSdf::SPREAD;
            const uint32_t width = static_cast<uint32_t>(row.size());
            for (uint32_t x = 0; x < width; ++x)
            {
                const Point point = {static_cast<double>(x) + 0.5 - GlyphSdf::SPREAD, point_y};
                int32_t winding = 0;
                for (const Crossing& crossing : crossings)
                {
                    winding += crossing.x > point.x ? crossing.direction : 0;
                }
                double nearest = std::numeric_limits<double>::max();
                for (const Segment& edge : edges)
                {
                    nearest = std::min(nearest, GetSquaredDistance(edge, point));
                }
                const double distance = winding != 0 ? std::sqrt(nearest) : -std::sqrt(nearest);
                row[x] = static_cast<uint8_t>(std::lround(std::clamp(0.5 + distance / RANGE, 0.0, 1.0) * 255.0));
            }
        }

        [[nodiscard]] uint32_t GetImageSize(double texels) noexcept
        {
            const double inner =
                std::clamp(std::ceil(texels - SIZE_ROUNDING), 0.0, static_cast<double>(GlyphSdf::TEXELS_PER_EM));
            return static_cast<uint32_t>(inner) + 2 * GlyphSdf::SPREAD;
        }
    }

    size_t GlyphKeyHash::operator()(const GlyphKey& key) const noexcept
    {
        return std::hash<uint64_t>{}(key.font_id * 0x9E3779B97F4A7C15ull + key.glyph_index);
    }

    Result<GlyphOutline> LoadGlyphOutline(const FontFace& font, uint32_t glyph_index)
    {
        IDWriteFontFace* face = font.GetNative().face.Get();
        // 範囲の外の番号を、DirectWrite がエラーにするとは限らない。
        if (glyph_index >= face->GetGlyphCount())
        {
            return std::unexpected(E_INVALIDARG);
        }
        const UINT16 index = static_cast<UINT16>(glyph_index);
        OutlineSink sink;
        const HRESULT result = face->GetGlyphRunOutline(1.0f, &index, nullptr, nullptr, 1, FALSE, FALSE, &sink);
        if (FAILED(result))
        {
            return std::unexpected(result);
        }
        if (sink.HasFailed())
        {
            return std::unexpected(E_FAIL);
        }
        return sink.Take();
    }

    GlyphSdf CreateGlyphSdf(const GlyphOutline& outline)
    {
        double min_x = std::numeric_limits<double>::max();
        double min_y = std::numeric_limits<double>::max();
        double max_x = std::numeric_limits<double>::lowest();
        double max_y = std::numeric_limits<double>::lowest();
        for (const auto& contour : outline.contours)
        {
            for (const Float2 point : contour)
            {
                min_x = std::min<double>(min_x, point.x);
                min_y = std::min<double>(min_y, point.y);
                max_x = std::max<double>(max_x, point.x);
                max_y = std::max<double>(max_y, point.y);
            }
        }
        const double longest = std::max(max_x - min_x, max_y - min_y);
        // 点が無いとき、1 点だけのとき、有限でない値のときは、形の無い字にする。
        if (!(longest > 0.0) || !std::isfinite(longest))
        {
            return {};
        }
        // 1 em より大きい字は、マスに入るように縮める。
        const double scale = std::min<double>(GlyphSdf::TEXELS_PER_EM, GlyphSdf::TEXELS_PER_EM / longest);

        // 輪郭の左下を原点にした、テクセルの値にする。
        std::vector<Segment> segments;
        for (const auto& contour : outline.contours)
        {
            const uint32_t point_count = static_cast<uint32_t>(contour.size());
            for (uint32_t i = 0; i < point_count; ++i)
            {
                const Float2 a = contour[i];
                const Float2 b = contour[(i + 1) % point_count];
                segments.push_back(
                    {{(a.x - min_x) * scale, (a.y - min_y) * scale}, {(b.x - min_x) * scale, (b.y - min_y) * scale}});
            }
        }
        const std::vector<Segment> edges = RemoveInnerEdges(segments);
        if (edges.empty())
        {
            return {};
        }

        GlyphSdf sdf;
        sdf.width = GetImageSize((max_x - min_x) * scale);
        sdf.height = GetImageSize((max_y - min_y) * scale);
        sdf.texels_per_em = static_cast<float>(scale);
        sdf.top_left = {static_cast<float>(min_x - GlyphSdf::SPREAD / scale),
                        static_cast<float>(max_y + GlyphSdf::SPREAD / scale)};
        sdf.pixels.resize(static_cast<size_t>(sdf.width) * sdf.height);
        const double top = (max_y - min_y) * scale + GlyphSdf::SPREAD;
        std::vector<Crossing> crossings;
        for (uint32_t y = 0; y < sdf.height; ++y)
        {
            FillRow(segments, edges, top - (static_cast<double>(y) + 0.5), crossings,
                    std::span<uint8_t>(sdf.pixels).subspan(static_cast<size_t>(y) * sdf.width, sdf.width));
        }
        return sdf;
    }
}

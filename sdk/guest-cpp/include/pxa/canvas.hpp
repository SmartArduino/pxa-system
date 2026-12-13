#pragma once

#include "core.hpp"
#include "assets.hpp"
#include <array>
#include <algorithm>
#include <optional>
#include <string_view>

namespace pxa::ui {

enum class ImageFit : std::uint8_t { contain, stretch, cover };
// UI 0.11 image-sampling. Default retains filtered rendering.
enum class ImageSampling : std::uint8_t { smooth, nearest };

struct CanvasRegion {
    std::int32_t x, y, width, height;
    constexpr bool operator==(const CanvasRegion&) const noexcept = default;
};

struct SliceCaps {
    std::uint16_t left, top, right, bottom;
};

namespace detail {
inline bool valid_source(const Asset& atlas, CanvasRegion source) noexcept {
    const auto& image = atlas.descriptor();
    return atlas && image.kind == AssetKind::image && source.x >= 0 && source.y >= 0 &&
        source.width > 0 && source.height > 0 && source.x <= image.width - source.width &&
        source.y <= image.height - source.height;
}

inline std::int64_t scale_edge(std::int64_t edge, std::int64_t extent,
                               std::int64_t original) noexcept {
    return (edge * extent + original / 2) / original;
}
}

// Commands occupy their final WRITE packet. No intermediate display list or
// heap allocation is needed; Capacity is the application's explicit budget.
template<std::size_t Capacity = 480>
class CanvasCommands {
    static_assert(Capacity >= 4 && Capacity <= wire::max_control_bytes - 32);
    friend class CanvasRef;
public:
    void reset() noexcept { used_ = 12; error_.reset(); clip_depth_ = 0; }
    std::size_t bytes_used() const noexcept { return used_ - 12; }
    bool same_commands(const CanvasCommands& other) const noexcept {
        return used_ == other.used_ && error_ == other.error_ && clip_depth_ == other.clip_depth_ &&
            std::equal(packet_.begin() + 12, packet_.begin() + used_, other.packet_.begin() + 12);
    }
    CanvasCommands& rect(std::int32_t x, std::int32_t y, std::uint32_t width,
                         std::uint32_t height, std::uint32_t rgba,
                         std::uint16_t radius = 0, std::uint16_t border_width = 0,
                         std::uint32_t border_rgba = 0) noexcept {
        if (!width || !height) return fail(Error::invalid_argument);
        auto out = record(1, 28);
        if (!out.empty()) {
            coordinates(out.data(), x, y, width, height);
            wire::put32(out.data() + 16, rgba);
            wire::put16(out.data() + 20, radius);
            wire::put16(out.data() + 22, border_width);
            wire::put32(out.data() + 24, border_rgba);
        }
        return *this;
    }
    CanvasCommands& ellipse(std::int32_t x, std::int32_t y, std::uint32_t width,
                            std::uint32_t height, std::uint32_t rgba,
                            std::uint16_t border_width = 0,
                            std::uint32_t border_rgba = 0) noexcept {
        if (!width || !height) return fail(Error::invalid_argument);
        auto out = record(2, 26);
        if (!out.empty()) {
            coordinates(out.data(), x, y, width, height);
            wire::put32(out.data() + 16, rgba);
            wire::put16(out.data() + 20, border_width);
            wire::put32(out.data() + 22, border_rgba);
        }
        return *this;
    }
    CanvasCommands& circle(std::int32_t center_x, std::int32_t center_y,
                           std::uint32_t radius, std::uint32_t rgba,
                           std::uint16_t border_width = 0,
                           std::uint32_t border_rgba = 0) noexcept {
        // Encode the existing ellipse primitive; reject unrepresentable bounds.
        const auto x = std::int64_t(center_x) - radius;
        const auto y = std::int64_t(center_y) - radius;
        if (!radius || radius > UINT32_MAX / 2 || x < INT32_MIN || y < INT32_MIN)
            return fail(Error::invalid_argument);
        return ellipse(static_cast<std::int32_t>(x), static_cast<std::int32_t>(y),
                       radius * 2, radius * 2, rgba, border_width, border_rgba);
    }
    CanvasCommands& line(std::int32_t x1, std::int32_t y1, std::int32_t x2,
                         std::int32_t y2, std::uint32_t rgba,
                         std::uint16_t width = 1) noexcept {
        if (!width) return fail(Error::invalid_argument);
        auto out = record(3, 22);
        if (!out.empty()) {
            coordinates(out.data(), x1, y1, static_cast<std::uint32_t>(x2),
                                             static_cast<std::uint32_t>(y2));
            wire::put32(out.data() + 16, rgba);
            wire::put16(out.data() + 20, width);
        }
        return *this;
    }
    // Degrees clockwise from the right; angles follow the Host Canvas ABI.
    CanvasCommands& arc(std::int32_t center_x, std::int32_t center_y,
                        std::uint32_t radius, std::uint16_t start_angle,
                        std::uint16_t end_angle, std::uint32_t rgba,
                        std::uint16_t width = 1) noexcept {
        if (!radius || radius > UINT16_MAX || !width)
            return fail(Error::invalid_argument);
        auto out = record(4, 22);
        if (!out.empty()) {
            wire::put32(out.data(), static_cast<std::uint32_t>(center_x));
            wire::put32(out.data() + 4, static_cast<std::uint32_t>(center_y));
            wire::put32(out.data() + 8, radius);
            wire::put16(out.data() + 12, start_angle);
            wire::put16(out.data() + 14, end_angle);
            wire::put32(out.data() + 16, rgba);
            wire::put16(out.data() + 20, width);
        }
        return *this;
    }
    CanvasCommands& text(std::int32_t x, std::int32_t y, std::uint32_t width,
                         std::uint32_t rgba, std::string_view value,
                         std::uint8_t font = 1, std::uint8_t align = 0) noexcept {
        if (!width || font > 3 || align > 2 || value.size() > UINT16_MAX - 18)
            return fail(Error::invalid_argument);
        auto out = record(5, static_cast<std::uint16_t>(18 + value.size()));
        if (!out.empty()) {
            wire::put32(out.data(), static_cast<std::uint32_t>(x));
            wire::put32(out.data() + 4, static_cast<std::uint32_t>(y));
            wire::put32(out.data() + 8, width);
            wire::put32(out.data() + 12, rgba);
            out[16] = std::byte(font); out[17] = std::byte(align);
            std::copy(value.begin(), value.end(), reinterpret_cast<char*>(out.data() + 18));
        }
        return *this;
    }
    // Font roles and alignment values match text(); vertical alignment is
    // 0=top, 1=middle, 2=bottom. Colors are always 0xRRGGBBAA.
    CanvasCommands& text_box(CanvasRegion box, std::uint32_t rgba,
                              std::string_view value, std::uint8_t font = 1,
                              std::uint8_t align = 0,
                              std::uint8_t vertical_align = 0) noexcept {
        if (box.width <= 0 || box.height <= 0 || font > 3 || align > 2 ||
            vertical_align > 2 || value.size() > UINT16_MAX - 24)
            return fail(Error::invalid_argument);
        auto out = record(9, static_cast<std::uint16_t>(24 + value.size()));
        if (!out.empty()) {
            coordinates(out.data(), box.x, box.y, box.width, box.height);
            wire::put32(out.data() + 16, rgba);
            out[20] = std::byte(font); out[21] = std::byte(align);
            out[22] = std::byte(vertical_align);
            std::copy(value.begin(), value.end(), reinterpret_cast<char*>(out.data() + 24));
        }
        return *this;
    }
    // Optional Host feature SIZED_TEXT (bit 11). One clipped line; size is native Surface pixels.
    CanvasCommands& text_sized(CanvasRegion box, std::uint32_t rgba,
        std::string_view value, std::uint16_t size_pixels, std::uint8_t align=0) noexcept {
        if (box.width <= 0 || box.height <= 0 || size_pixels < 8 || size_pixels > 128 ||
            align > 2 || value.size() > UINT16_MAX-24)
            return fail(Error::invalid_argument);
        auto out=record(12, static_cast<std::uint16_t>(24+value.size()));
        if (!out.empty()) {
            coordinates(out.data(),box.x,box.y,box.width,box.height);
            wire::put32(out.data()+16,rgba);wire::put16(out.data()+20,size_pixels);
            out[22]=std::byte(align);
            std::copy(value.begin(),value.end(),reinterpret_cast<char*>(out.data()+24));
        }
        return *this;
    }
    CanvasCommands& clip(CanvasRegion region) noexcept {
        if (region.width <= 0 || region.height <= 0)
            return fail(Error::invalid_argument);
        auto out = record(7, 16);
        if (!out.empty()) {
            coordinates(out.data(), region.x, region.y, region.width, region.height);
            ++clip_depth_;
        }
        return *this;
    }
    // Retained immutable IMAGE handle. No pixel data is copied into commands.
    CanvasCommands& image(CanvasRegion box, std::uint64_t handle,
                          ImageFit fit = ImageFit::contain, std::uint8_t opacity = 255,
                          ImageSampling sampling = ImageSampling::smooth) noexcept {
        if (!handle || box.width <= 0 || box.height <= 0 || std::uint8_t(fit) > 2 || std::uint8_t(sampling) > 1)
            return fail(Error::invalid_argument);
        auto out = record(11, 26, sampling == ImageSampling::nearest ? 1 : 0);
        if (!out.empty()) {
            coordinates(out.data(), box.x, box.y, box.width, box.height);
            out[16] = std::byte(opacity); out[17] = std::byte(fit);
            wire::put64(out.data()+18, handle);
        }
        return *this;
    }
    CanvasCommands& image(CanvasRegion box, const Asset& asset,
                          ImageFit fit = ImageFit::contain, std::uint8_t opacity = 255,
                          ImageSampling sampling = ImageSampling::smooth) noexcept {
        if (asset.descriptor().kind != AssetKind::image) return fail(Error::invalid_argument);
        return image(box, asset.handle(), fit, opacity, sampling);
    }
    CanvasCommands& image_region(CanvasRegion box, const Asset& atlas, CanvasRegion source,
        ImageFit fit = ImageFit::contain, std::uint8_t opacity = 255,
        ImageSampling sampling = ImageSampling::nearest, std::uint32_t reveal_q16 = 65536) noexcept {
        if (error_) return *this;
        if (!detail::valid_source(atlas, source) || box.width <= 0 || box.height <= 0 ||
            std::uint8_t(fit) > 2 || std::uint8_t(sampling) > 1 || reveal_q16 > 65536)
            return fail(Error::invalid_argument);
        using detail::scale_edge;
        const auto visible = scale_edge(reveal_q16, box.width, 65536);
        if (!visible || !opacity) return *this;
        std::int64_t width = box.width, height = box.height;
        if (fit != ImageFit::stretch) {
            const bool wider = width * source.height > height * source.width;
            if (wider == (fit == ImageFit::contain))
                width = std::max<std::int64_t>(1, scale_edge(source.width, height, source.height));
            else height = std::max<std::int64_t>(1, scale_edge(source.height, width, source.width));
        }
        if (width > INT32_MAX || height > INT32_MAX) return fail(Error::limit_exceeded);
        const auto left = box.x + (box.width - width) / 2;
        const auto top = box.y + (box.height - height) / 2;
        const auto clip_left = std::max<std::int64_t>(left, box.x);
        const auto clip_top = std::max<std::int64_t>(top, box.y);
        const auto clip_right = std::min(left + width, box.x + visible);
        const auto clip_bottom = std::min(top + height, std::int64_t(box.y) + box.height);
        if (clip_left >= clip_right) return *this;
        const auto& image = atlas.descriptor();
        const auto origin_x = left - scale_edge(source.x, width, source.width);
        const auto origin_y = top - scale_edge(source.y, height, source.height);
        const auto sheet_width = scale_edge(image.width, width, source.width);
        const auto sheet_height = scale_edge(image.height, height, source.height);
        if (origin_x < INT32_MIN || origin_y < INT32_MIN || sheet_width > INT32_MAX ||
            sheet_height > INT32_MAX || origin_x + sheet_width > INT32_MAX ||
            origin_y + sheet_height > INT32_MAX || clip_right > INT32_MAX || clip_bottom > INT32_MAX ||
            packet_.size() - used_ < 54) return fail(Error::limit_exceeded);
        return clip({int(clip_left), int(clip_top), int(clip_right-clip_left), int(clip_bottom-clip_top)})
            .image({int(origin_x), int(origin_y), int(sheet_width), int(sheet_height)},
                   atlas, ImageFit::stretch, opacity, sampling).pop_clip();
    }
    CanvasCommands& meter(CanvasRegion box, const Asset& atlas, CanvasRegion rail,
                          CanvasRegion fill, std::uint32_t value_q16,
                          ImageSampling sampling = ImageSampling::nearest) noexcept {
        const auto start = used_;
        image_region(box, atlas, rail, ImageFit::stretch, 255, sampling);
        image_region(box, atlas, fill, ImageFit::stretch, 255, sampling, value_q16);
        if (error_) used_ = start;
        return *this;
    }
    CanvasCommands& nine_patch(CanvasRegion box, const Asset& atlas, CanvasRegion source,
                               SliceCaps caps, std::uint8_t opacity = 255,
                               ImageSampling sampling = ImageSampling::nearest) noexcept {
        const int horizontal = caps.left + caps.right, vertical = caps.top + caps.bottom;
        if (!detail::valid_source(atlas, source) || horizontal >= source.width || vertical >= source.height ||
            box.width <= 0 || box.height <= 0 || box.x > INT32_MAX - box.width || box.y > INT32_MAX - box.height)
            return fail(Error::invalid_argument);
        int numerator = 1, denominator = 1;
        if (horizontal > box.width) { numerator = box.width; denominator = horizontal; }
        if (std::int64_t(vertical) * numerator > std::int64_t(box.height) * denominator) {
            numerator = box.height; denominator = vertical;
        }
        auto scaled = [&](int edge) { return int(detail::scale_edge(edge, numerator, denominator)); };
        const int src_x[] = {0, caps.left, source.width-caps.right, source.width};
        const int src_y[] = {0, caps.top, source.height-caps.bottom, source.height};
        const int dst_x[] = {0, scaled(caps.left), box.width-scaled(horizontal)+scaled(caps.left), box.width};
        const int dst_y[] = {0, scaled(caps.top), box.height-scaled(vertical)+scaled(caps.top), box.height};
        const auto start = used_;
        for (int row = 0; row < 3; ++row) for (int col = 0; col < 3; ++col) {
            const int width = dst_x[col+1] - dst_x[col], height = dst_y[row+1] - dst_y[row];
            if (!width || !height) continue;
            image_region({box.x + dst_x[col], box.y + dst_y[row], width, height}, atlas,
                {source.x + src_x[col], source.y + src_y[row], src_x[col+1]-src_x[col],
                 src_y[row+1]-src_y[row]}, ImageFit::stretch, opacity, sampling);
            if (error_) { used_ = start; return *this; }
        }
        return *this;
    }
    CanvasCommands& pop_clip() noexcept {
        if (!clip_depth_) return fail(Error::bad_state);
        record(8, 0);
        if (!error_) --clip_depth_;
        return *this;
    }
private:
    CanvasCommands& fail(Error error) noexcept { if (!error_) error_ = error; return *this; }
    static void coordinates(std::byte* out, std::int32_t x, std::int32_t y,
                            std::uint32_t width, std::uint32_t height) noexcept {
        wire::put32(out, static_cast<std::uint32_t>(x));
        wire::put32(out + 4, static_cast<std::uint32_t>(y));
        wire::put32(out + 8, width); wire::put32(out + 12, height);
    }
    std::span<std::byte> record(std::uint8_t type, std::uint16_t payload, std::uint8_t flags = 0) noexcept {
        if (error_) return {};
        const auto size = std::size_t(payload) + 4;
        if (size > packet_.size() - used_) { fail(Error::limit_exceeded); return {}; }
        auto* out = packet_.data() + used_;
        std::fill_n(out, size, std::byte{});
        out[0] = std::byte(type); out[1] = std::byte(flags); wire::put16(out + 2, payload);
        used_ += size;
        return {out + 4, std::size_t(payload)};
    }
    std::array<std::byte, 12 + Capacity> packet_{};
    std::size_t used_ = 12;
    std::optional<Error> error_;
    std::uint16_t clip_depth_ = 0;
};

class CanvasRef {
    template<class, std::size_t, std::size_t, std::size_t, std::size_t> friend class Page;
public:
    CanvasRef() = default;
    CanvasRef(const CanvasRef&) = delete;
    CanvasRef& operator=(const CanvasRef&) = delete;
    bool mounted() const noexcept { return owner_ != nullptr; }
    template<std::size_t Capacity>
    Result<void> present(CanvasCommands<Capacity>& commands,
                         std::span<const CanvasRegion> dirty = {}) noexcept {
        return present(std::span<CanvasCommands<Capacity>>(&commands,1),dirty);
    }
    // Several complete WRITE packets can share one retained frame and PRESENT.
    template<std::size_t Capacity>
    Result<void> present(std::span<CanvasCommands<Capacity>> batches,
                         std::span<const CanvasRegion> dirty = {}) noexcept {
        if (!mounted() || !transport_) return std::unexpected(Error::bad_state);
        for(auto& commands:batches) {
            if(commands.error_) return std::unexpected(*commands.error_);
            if(commands.clip_depth_) return std::unexpected(Error::invalid_argument);
        }
        if (dirty.size() > 4)
            return std::unexpected(Error::invalid_argument);
        for (const auto& region : dirty)
            if (region.width <= 0 || region.height <= 0)
                return std::unexpected(Error::invalid_argument);
        if (frame_ == UINT32_MAX) return std::unexpected(Error::limit_exceeded);
        // BEGIN consumes this generation even when WRITE/PRESENT fails.
        const auto frame = ++frame_;
        std::array<std::byte, 16> begin{};
        wire::put32(begin.data(), 1); wire::put32(begin.data() + 4, node_);
        wire::put32(begin.data() + 8, frame);
        auto result = transport_->send(3, 7, 0, begin);
        if (!result) return result;
        for(auto& commands:batches) {
            if(!commands.bytes_used())continue;
            auto* prefix = commands.packet_.data();
            wire::put32(prefix, 1); wire::put32(prefix + 4, node_);
            wire::put32(prefix + 8, frame);
            result = transport_->send(3, 8, 0,
                std::span{commands.packet_}.first(commands.used_));
            if (!result) return result;
        }
        std::array<std::byte, 13 + 4 * 16> present{};
        wire::put32(present.data(), 1); wire::put32(present.data() + 4, node_);
        wire::put32(present.data() + 8, frame);
        present[12] = std::byte(dirty.size());
        for (std::size_t i = 0; i < dirty.size(); ++i) {
            const auto& r = dirty[i];
            CanvasCommands<>::coordinates(present.data() + 13 + i * 16,
                                           r.x, r.y, r.width, r.height);
        }
        return transport_->send(3, 9, 0, std::span{present}.first(13 + dirty.size() * 16));
    }
private:
    Transport* transport_ = nullptr;
    void* owner_ = nullptr;
    std::uint32_t node_ = 0, frame_ = 0;
};

} // namespace pxa::ui

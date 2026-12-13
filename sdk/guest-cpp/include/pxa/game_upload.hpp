#pragma once
#include "game.hpp"
#include <algorithm>
#include <bit>
#include <cstring>

namespace pxa::game {
// Optional procedural-resource uploader. Scratch belongs to the caller and
// can be reused immediately after the synchronous Host copy; no hidden cache.
class Upload {
public:
    static constexpr std::size_t header_bytes = 20;
    Upload(Renderer& renderer, std::span<std::byte> scratch) noexcept
        : renderer_(renderer), scratch_(scratch) {}
    Result<void> texture(AtlasBinding slot, std::uint16_t width,
                         std::uint16_t height,
                         std::span<const std::byte> pixels) noexcept {
        return send_texture(2, slot, 0, 0, width, height, pixels);
    }
    Result<void> update_region(AtlasBinding slot, std::uint16_t left, std::uint16_t top,
                               std::uint16_t width, std::uint16_t height,
                               std::span<const std::byte> pixels, std::size_t stride = 0) noexcept {
        if (!renderer_.supports(RenderCapability::region_upload))
            return std::unexpected(Error::unsupported);
        return send_texture(4, slot, left, top, width, height, pixels, stride);
    }
    Result<void> palette(std::span<const std::uint16_t> colors,
                         std::uint16_t light_levels = 1) noexcept {
        return send_palette(light_levels == 1 ? 1 : 3, 0, colors, light_levels);
    }
    Result<void> update_palette(std::uint16_t first_row,
                                std::span<const std::uint16_t> colors) noexcept {
        if (!renderer_.supports(RenderCapability::region_upload))
            return std::unexpected(Error::unsupported);
        if (colors.size() > 256u * 256u) return std::unexpected(Error::invalid_argument);
        return send_palette(5, first_row, colors, static_cast<std::uint16_t>(colors.size()/256));
    }
private:
    Result<void> send_texture(std::uint8_t kind, AtlasBinding slot,
                              std::uint16_t left, std::uint16_t top,
                              std::uint16_t width, std::uint16_t height,
                              std::span<const std::byte> pixels, std::size_t stride = 0) noexcept {
        const auto packed = std::size_t(width) * height;
        if (!width || !height || left+width>256 || top+height>256 ||
            (!stride && pixels.size() != packed) || (stride && (stride < width || pixels.size() < width ||
            (pixels.size() - width) / stride < std::size_t(height - 1))) ||
            slot.slot >= limits::texture_slots || (renderer_.info().max_textures &&
            slot.slot >= renderer_.info().max_textures) ||
            (renderer_.info().max_texture_dimension &&
             (left+width > renderer_.info().max_texture_dimension ||
              top+height > renderer_.info().max_texture_dimension)))
            return std::unexpected(Error::invalid_argument);
        if (slot.slot >= 16 && !renderer_.supports(RenderCapability::texture_slots_48))
            return std::unexpected(Error::unsupported);
        if (stride > width && height > 1) {
            if (scratch_.size() < header_bytes + packed) return std::unexpected(Error::limit_exceeded);
            auto* destination = scratch_.data() + header_bytes;
            auto copy_row = [&](std::size_t row) {
                std::memmove(destination + row * width, pixels.data() + row * stride, width);
            };
            std::size_t split = 0;
            while (split < height && reinterpret_cast<std::uintptr_t>(destination + split * width) >
                   reinterpret_cast<std::uintptr_t>(pixels.data() + split * stride)) ++split;
            for (auto row = split; row > 0; --row) copy_row(row - 1);
            for (auto row = split; row < height; ++row) copy_row(row);
            pixels = scratch_.subspan(header_bytes, packed);
        }
        return send(kind, slot.slot, width, height, pixels.first(packed), left, top);
    }
    Result<void> send_palette(std::uint8_t kind, std::uint16_t first_row,
                              std::span<const std::uint16_t> colors,
                              std::uint16_t light_levels) noexcept {
        if (!light_levels || first_row + light_levels > 256 ||
            colors.size() != std::size_t(light_levels)*256)
            return std::unexpected(Error::invalid_argument);
        if (scratch_.size() < header_bytes + colors.size()*2)
            return std::unexpected(Error::limit_exceeded);
        auto* payload=scratch_.data()+header_bytes;
        if (payload != std::as_bytes(colors).data())
            std::memmove(payload,colors.data(),colors.size_bytes());
        if constexpr (std::endian::native != std::endian::little) {
            for (std::size_t index=0;index<colors.size();++index) {
                std::uint16_t color;
                std::memcpy(&color,payload+2*index,2);
                wire::put16(payload+2*index,color);
            }
        }
        return send(kind,0,256,light_levels,
                    scratch_.subspan(header_bytes,colors.size()*2),0,first_row);
    }
    Result<void> send(std::uint8_t kind,std::uint8_t slot,std::uint16_t width,
                      std::uint16_t height,std::span<const std::byte> payload,
                      std::uint16_t left,std::uint16_t top) noexcept {
        if (scratch_.size()<header_bytes+payload.size())
            return std::unexpected(Error::limit_exceeded);
        auto* out=scratch_.data();
        if (payload.data()!=out+header_bytes)
            std::memmove(out+header_bytes,payload.data(),payload.size());
        wire::put32(out,0x52555850);wire::put16(out+4,1);wire::put16(out+6,7);
        out[8]=std::byte(kind);out[9]=std::byte(slot);
        out[10]=std::byte(left);out[11]=std::byte(top);
        wire::put16(out+12,width);wire::put16(out+14,height);
        wire::put32(out+16,static_cast<std::uint32_t>(payload.size()));
        const auto size=header_bytes+payload.size();
        auto result=renderer_.transport().io(renderer_.handle(),0x100,scratch_.first(size));
        if(!result)return std::unexpected(result.error());
        return *result==size?Result<void>{}:Result<void>{std::unexpected(Error::protocol_error)};
    }
    Renderer& renderer_;
    std::span<std::byte> scratch_;
};
} // namespace pxa::game

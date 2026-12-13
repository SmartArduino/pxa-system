#pragma once

#include "game_service.hpp"
#include <algorithm>

namespace pxa::game {

struct MemoryAllowance {
    std::uint32_t limit, largest_block;
    std::uint32_t reserve = 0, retiring = 0;
};

struct PlanBudget {
    MemoryAllowance internal, external;
    std::uint32_t capabilities;
    std::uint8_t texture_slots = 16, mailbox_slots = 3;
};

struct GroupCost {
    std::uint32_t resident = 0, largest_block = 0, temporary = 0;
};

struct AssetGroup {
    GroupCost internal, external;
    std::uint64_t texture_mask = 0;
    bool palette = false;
    std::uint32_t required_capabilities = 0;
};

struct RenderCandidate {
    RenderOptions options;
    std::uint64_t required_groups = 0, preferred_groups = 0;
    std::uint32_t required_capabilities = 0;
};

enum class PlanReason : std::uint8_t {
    fits, invalid, unsupported, slot_limit, binding_conflict, largest_block, reserve, in_flight
};

struct MemoryEstimate {
    std::uint64_t resident = 0, peak = 0, largest_block = 0, temporary = 0;

    constexpr void add(std::uint64_t bytes, std::uint64_t block, std::uint64_t transient = 0) noexcept {
        resident += bytes;
        temporary = std::max(temporary, transient);
        largest_block = std::max({largest_block, block, transient});
    }
    constexpr PlanReason check(MemoryAllowance allowance) noexcept {
        peak = resident + temporary + allowance.retiring;
        if (largest_block > allowance.largest_block) return PlanReason::largest_block;
        if (resident + temporary + allowance.reserve > allowance.limit) return PlanReason::reserve;
        if (peak + allowance.reserve > allowance.limit) return PlanReason::in_flight;
        return PlanReason::fits;
    }
};

struct PlanEstimate {
    MemoryEstimate internal, external;
    std::uint64_t selected_groups = 0, texture_mask = 0;
    bool palette = false;
    PlanReason reason = PlanReason::invalid;
    PlanReason first_omission = PlanReason::fits;
    constexpr bool fits() const noexcept { return reason == PlanReason::fits; }
};

constexpr PlanEstimate estimate(const RenderCandidate& candidate, std::span<const AssetGroup> manifest,
                                const PlanBudget& budget) noexcept {
    PlanEstimate result{};
    const auto& options = candidate.options;
    const auto requested = candidate.required_groups | candidate.preferred_groups;
    if (!options.width || !options.height || options.scale || options.buffers < 2 || options.buffers > 3 ||
        unsigned(options.scratch) > 2 || options.max_draw_bytes < 32 ||
        options.max_draw_bytes > limits::draw_list_bytes || budget.texture_slots > limits::texture_slots ||
        (!options.borrow_commands && !budget.mailbox_slots) || manifest.size() > 64 ||
        (manifest.size() < 64 && (requested >> manifest.size())) ||
        (candidate.required_groups & candidate.preferred_groups)) return result;
    if (candidate.required_capabilities & ~budget.capabilities) {
        result.reason = PlanReason::unsupported;
        return result;
    }
    const auto slots = (budget.capabilities & capability_bit(RenderCapability::texture_slots_48))
        ? budget.texture_slots : std::min<unsigned>(budget.texture_slots, 16);
    const auto frame = std::uint64_t(options.width) * options.height * 2;
    const auto scratch = options.scratch == Scratch::depth16 ? frame :
        options.scratch == Scratch::coverage_2bit ? ((options.width + 7u) / 8u) * options.height * 2u : 0;
    result.external.add(frame * options.buffers, frame);
    result.external.add(scratch, scratch);
    if (!options.borrow_commands)
        result.external.add(std::uint64_t(options.max_draw_bytes) * budget.mailbox_slots, options.max_draw_bytes);
    auto check = [&](PlanEstimate& trial) {
        auto internal = trial.internal.check(budget.internal);
        auto external = trial.external.check(budget.external);
        return internal == PlanReason::fits ? external : internal;
    };
    auto add_group = [&](PlanEstimate& trial, std::size_t index) {
        const auto& group = manifest[index];
        if (group.required_capabilities & ~budget.capabilities) return PlanReason::unsupported;
        if (group.texture_mask >> slots) return PlanReason::slot_limit;
        if ((trial.texture_mask & group.texture_mask) || (trial.palette && group.palette))
            return PlanReason::binding_conflict;
        if (group.internal.largest_block > group.internal.resident ||
            group.external.largest_block > group.external.resident) return PlanReason::invalid;
        auto charge = [](MemoryEstimate& total, GroupCost cost) {
            total.add(cost.resident, cost.largest_block ? cost.largest_block : cost.resident, cost.temporary);
        };
        charge(trial.internal, group.internal);
        charge(trial.external, group.external);
        trial.selected_groups |= std::uint64_t{1} << index;
        trial.texture_mask |= group.texture_mask;
        trial.palette |= group.palette;
        return PlanReason::fits;
    };
    for (std::size_t index = 0; index < manifest.size(); ++index) {
        if (!(candidate.required_groups & (std::uint64_t{1} << index))) continue;
        result.reason = add_group(result, index);
        if (!result.fits()) return result;
    }
    result.reason = check(result);
    if (!result.fits()) return result;
    for (std::size_t index = 0; index < manifest.size(); ++index) {
        if (!(candidate.preferred_groups & (std::uint64_t{1} << index))) continue;
        auto trial = result;
        auto reason = add_group(trial, index);
        if (reason == PlanReason::fits) reason = check(trial);
        if (reason == PlanReason::fits) result = trial;
        else if (result.first_omission == PlanReason::fits) result.first_omission = reason;
    }
    return result;
}

constexpr Result<std::size_t> plan(std::span<const RenderCandidate> candidates,
    std::span<const AssetGroup> manifest, const PlanBudget& budget,
    std::span<PlanEstimate> reports) noexcept {
    if (candidates.empty() || reports.size() < candidates.size() || manifest.size() > 64)
        return std::unexpected(Error::invalid_argument);
    std::size_t selected = candidates.size();
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        reports[index] = estimate(candidates[index], manifest, budget);
        if (selected == candidates.size() && reports[index].fits()) selected = index;
    }
    if (selected == candidates.size()) return std::unexpected(Error::resource_limit);
    return selected;
}

}

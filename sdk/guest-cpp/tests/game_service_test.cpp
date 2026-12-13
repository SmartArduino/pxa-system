#include "../../testing/pxa_control_capture.h"
#include <pxa/app.hpp>
#include <pxa/game_plan.hpp>

#include <array>
#include <cassert>

static std::uint64_t request_token;
static std::uint16_t request_opcode;
static std::size_t request_payload_size;
static int closes;
static pxa::Error result_error = pxa::Error::bad_state;
static bool created;
static bool fixed_mode;
static bool borrow_commands;
static unsigned corrupt_offset;
static std::byte corrupt_value;

extern "C" std::int32_t pxa_test_control(const std::uint8_t* data,
                                      std::uint32_t size) {
    auto* bytes = reinterpret_cast<const std::byte*>(data);
    assert(size >= pxa::wire::header_bytes);
    auto service = pxa::wire::get16(bytes);
    auto opcode = pxa::wire::get16(bytes + 2);
    if (service == 18) {
        assert(opcode == (fixed_mode ? 1 : 2));
        request_opcode = opcode;
        request_token = pxa::wire::get64(bytes + 4);
        request_payload_size = pxa::wire::get32(bytes + 12);
        assert(request_token != 0 && request_payload_size == 12);
        assert(size == pxa::wire::header_bytes + request_payload_size);
        assert(pxa::wire::get16(bytes + 20) == (fixed_mode ? 160 : 0));
        assert(pxa::wire::get16(bytes + 22) == (fixed_mode ? 120 : 0));
        assert(std::to_integer<unsigned>(bytes[20 + 4]) == 2);
        assert(std::to_integer<unsigned>(bytes[20 + 5]) ==
               (static_cast<unsigned>(fixed_mode) | (borrow_commands ? 2u : 0u)));
    } else {
        assert(service == 1 && opcode == 2);
        assert(pxa::wire::get64(bytes + 20) == 77);
        ++closes;
    }
    return 0;
}

extern "C" std::int32_t pxa_io(std::uint64_t, std::uint32_t,
                                  std::uint8_t*, std::uint32_t) {
    assert(false);
    return -1;
}

pxa::Task<void> create_renderer(pxa::Context& context) {
    pxa::game::RenderOptions options;
    options.borrow_commands = borrow_commands;
    if (fixed_mode) {
        options.width = 160;
        options.height = 120;
        options.direct_scanout = true;
    }
    auto renderer = co_await context.game().create(options);
    if (!renderer) {
        result_error = renderer.error();
        co_return pxa::Result<void>{};
    }
    assert(renderer->handle() == 77);
    assert(renderer->capabilities() == 9);
    assert(renderer->info().max_draw_bytes == 4096);
    assert(renderer->info().render_width == 160);
    assert(renderer->info().render_height == 120);
    assert(renderer->info().render_scale == (fixed_mode ? 0 : 2));
    created = true;
    co_return pxa::Result<void>{};
}

struct GameApp {
    pxa::Result<void> on_start(pxa::Context& context) {
        return context.tasks().start(create_renderer(context));
    }
};

PXA_APPLICATION(GameApp)

static void deliver(std::int32_t status) {
    std::array<std::byte, 56> event{};
    pxa::wire::put16(event.data(), 18);
    pxa::wire::put16(event.data() + 2, request_opcode);
    pxa::wire::put64(event.data() + 4, request_token);
    const auto payload_size = status == 0 ? (fixed_mode ? 24u : 36u) : 4u;
    pxa::wire::put32(event.data() + 12, payload_size);
    pxa::wire::put32(event.data() + 20,
                     static_cast<std::uint32_t>(status));
    if (status == 0) {
        pxa::wire::put64(event.data() + 24, 77);
        pxa::wire::put32(event.data() + 32, 9);
        pxa::wire::put32(event.data() + 36, 4096);
        pxa::wire::put16(event.data() + 40, 256);
        event[42] = std::byte{48};
        if (!fixed_mode) {
            pxa::wire::put16(event.data() + 44, 320);
            pxa::wire::put16(event.data() + 46, 240);
            pxa::wire::put16(event.data() + 48, 160);
            pxa::wire::put16(event.data() + 50, 120);
            event[52] = std::byte{2};
            event[53] = std::byte{3};
        }
    }
    if (corrupt_offset) event[corrupt_offset] = corrupt_value;
    assert(pxa_app_on_event(
               reinterpret_cast<const std::uint8_t*>(event.data()),
               pxa::wire::header_bytes + payload_size) == 1);
}

static void test_plan() {
    using namespace pxa::game;
    constexpr PlanBudget budget{.internal = {1024, 512}, .external = {10000, 6000, 100, 500},
                                .capabilities = 0};
    constexpr std::array<AssetGroup, 3> groups{{
        {.internal = {512, 512}, .external = {400, 400, 60}, .texture_mask = 1, .palette = true},
        {.internal = {}, .external = {6500, 6500}, .texture_mask = 2},
        {.internal = {}, .external = {200, 200}, .texture_mask = 2}}};
    constexpr RenderCandidate base{.options = {.width = 40, .height = 40, .borrow_commands = true,
                                               .max_draw_bytes = 1024},
                                   .required_groups = 1, .preferred_groups = 6};
    static_assert(estimate(base, groups, budget).selected_groups == 5);
    auto large = base;
    large.options.scratch = Scratch::depth16;
    std::array candidates{large, base};
    std::array<PlanEstimate, 2> reports{};
    auto selected = plan(candidates, groups, budget, reports);
    assert(selected && *selected == 1 && reports[0].reason == PlanReason::reserve);
    assert(reports[1].external.resident == 7000 && reports[1].external.peak == 7560);
    assert(reports[1].first_omission == PlanReason::largest_block);
    assert(reports[1].texture_mask == 3 && reports[1].palette);
    auto limited = budget;
    limited.external.retiring = 3200;
    assert(plan(candidates, groups, limited, reports).error() == pxa::Error::resource_limit);
    assert(reports[1].reason == PlanReason::in_flight);
    limited = budget;
    limited.texture_slots = 0;
    assert(estimate(base, groups, limited).reason == PlanReason::slot_limit);
    auto queued = base;
    queued.options.borrow_commands = false;
    assert(estimate(queued, groups, budget).external.resident == 6400 + 400 + 3072);
    queued.options.width = queued.options.height = UINT16_MAX;
    assert(estimate(queued, groups, budget).external.resident > UINT32_MAX);
    auto conflict = base;
    conflict.required_groups = 6;
    conflict.preferred_groups = 0;
    assert(estimate(conflict, groups, budget).reason == PlanReason::binding_conflict);
    conflict.required_groups = 8;
    assert(estimate(conflict, groups, budget).reason == PlanReason::invalid);
    assert(plan(candidates, groups, budget, {}).error() == pxa::Error::invalid_argument);
}

int main() {
    test_plan();
    assert(pxa_app_start(nullptr, 0) == 0);
    deliver(0);
    assert(created && closes == 1);
    pxa_app_stop(0);

    created = false;
    fixed_mode = true;
    assert(pxa_app_start(nullptr, 0) == 0);
    deliver(0);
    assert(created && closes == 2);
    pxa_app_stop(0);

    created = false;
    assert(pxa_app_start(nullptr, 0) == 0);
    deliver(static_cast<std::int32_t>(pxa::Error::denied));
    assert(!created && result_error == pxa::Error::denied);
    pxa_app_stop(0);
    assert(closes == 2);

    // A successful Host result still needs semantic validation. A malformed
    // result carrying a valid handle must close it exactly once on every exit.
    struct Corruption { unsigned offset; std::byte value; bool fixed; };
    constexpr Corruption corruptions[] = {
        {36, std::byte{31}, true}, // capacity exceeds the requested 4096
        {37, std::byte{0}, true},  // zero capacity
        {37, std::byte{0xff}, true}, // capacity exceeds wire maximum
        {41, std::byte{0}, true},  // zero texture dimension
        {41, std::byte{2}, true},  // texture dimension exceeds wire maximum
        {42, std::byte{0}, true}, {42, std::byte{49}, true},
        {43, std::byte{1}, true}, // reserved
        {44, std::byte{1}, false}, // inconsistent display width
        {48, std::byte{0}, false}, // zero render width
        {50, std::byte{0}, false}, // zero render height
        {52, std::byte{0}, false}, {52, std::byte{5}, false},
        {53, std::byte{1}, false}, // negotiated scale absent from mask
        {53, std::byte{0x83}, false}, // unknown scale bit
        {54, std::byte{1}, false}, {55, std::byte{1}, false},
    };
    for (const auto& mutation : corruptions) {
        const auto previous_closes = closes;
        fixed_mode = mutation.fixed;
        corrupt_offset = mutation.offset;
        corrupt_value = mutation.value;
        created = false;
        assert(pxa_app_start(nullptr, 0) == 0);
        deliver(0);
        assert(!created && result_error == pxa::Error::protocol_error);
        assert(closes == previous_closes + 1);
        pxa_app_stop(0);
        assert(closes == previous_closes + 1);
    }
    corrupt_offset = 0;
    borrow_commands = true;
    for (const bool fixed : {false, true}) {
        fixed_mode = fixed;
        const auto previous_closes = closes;
        assert(pxa_app_start(nullptr, 0) == 0);
        deliver(0);
        assert(created && closes == previous_closes + 1);
        pxa_app_stop(0);
    }
}

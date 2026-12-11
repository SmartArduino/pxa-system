#include "pxsys/reference_layout.h"

#include <string.h>

pxsys_status_t pxsys_reference_input_method_rect(
    const pxsys_display_profile_t* display, pxsys_rect_t* output) {
    pxsys_rect_t content;
    if (output == NULL ||
        pxsys_display_content_rect(display, &content) != PXSYS_STATUS_OK)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    uint32_t gap = pxsys_reference_display_scale_px(display, 8);
    if (display->shape == PXSYS_DISPLAY_SHAPE_CIRCLE && gap < display->height / 10)
        gap = display->height / 10;
    if (gap >= content.height) gap = 0;
    output->height = content.height * 43 / 100;
    if (output->height == 0) output->height = 1;
    if (gap > content.height - output->height) gap = content.height - output->height;
    output->y = content.y + (int32_t)(content.height - gap - output->height);
    int32_t bottom = output->y + (int32_t)output->height - 1;
    int32_t left = content.x;
    int32_t right = content.x + (int32_t)content.width - 1;
    int32_t middle = content.x + (int32_t)content.width / 2;
    if (!pxsys_display_contains_point(display,middle,output->y) ||
        !pxsys_display_contains_point(display,middle,bottom))
        return PXSYS_STATUS_UNAVAILABLE;
    /* Circular and rounded profiles are convex. Effective insets cover cutouts.
     * Binary search both ends using the top and bottom corners, no allocation. */
    int32_t low = left, high = middle;
    while (low < high) {
        int32_t x = low + (high - low) / 2;
        if (pxsys_display_contains_point(display,x,output->y) &&
            pxsys_display_contains_point(display,x,bottom)) high=x;
        else low=x+1;
    }
    left=low; low=middle; high=right;
    while (low < high) {
        int32_t x = low + (high - low + 1) / 2;
        if (pxsys_display_contains_point(display,x,output->y) &&
            pxsys_display_contains_point(display,x,bottom)) low=x;
        else high=x-1;
    }
    output->x=left; output->width=(uint32_t)(low-left+1);
    return PXSYS_STATUS_OK;
}

uint16_t pxsys_reference_display_scale_px(
    const pxsys_display_profile_t* display, uint16_t pixels) {
    uint32_t percent = display != NULL ? display->density_dpi / 2u : 100u;
    if (percent < 100u) percent = 100u;
    if (percent > 150u) percent = 150u;
    uint32_t scaled = ((uint32_t)pixels * percent + 50u) / 100u;
    return scaled > UINT16_MAX ? UINT16_MAX : (uint16_t)scaled;
}

void pxsys_reference_theme_adapt_display(
    const pxsys_display_profile_t* display, pxsys_theme_snapshot_t* theme) {
    size_t role;
    if (theme == NULL) return;
    theme->base_font_px = pxsys_reference_display_scale_px(display, theme->base_font_px);
    theme->base_spacing_px = pxsys_reference_display_scale_px(display, theme->base_spacing_px);
    theme->base_radius_px = pxsys_reference_display_scale_px(display, theme->base_radius_px);
    for (role = 0; role < PXSYS_TYPOGRAPHY_ROLE_COUNT; ++role)
        theme->typography_px[role] = pxsys_reference_display_scale_px(display, theme->typography_px[role]);
}

static uint32_t minimum(uint32_t left, uint32_t right) {
    return left < right ? left : right;
}

static pxsys_rect_t inset_rect(pxsys_rect_t rect, uint32_t horizontal_inset,
                               uint32_t vertical_inset) {
    if (horizontal_inset * 2u >= rect.width)
        horizontal_inset = rect.width > 2u ? (rect.width - 1u) / 2u : 0;
    if (vertical_inset * 2u >= rect.height)
        vertical_inset = rect.height > 2u ? (rect.height - 1u) / 2u : 0;
    rect.x += (int32_t)horizontal_inset;
    rect.y += (int32_t)vertical_inset;
    rect.width -= horizontal_inset * 2u;
    rect.height -= vertical_inset * 2u;
    return rect;
}

pxsys_rect_t pxsys_reference_circle_band(uint32_t diameter, uint32_t y,
                                         uint32_t height, uint32_t padding) {
    if (diameter > INT32_MAX || y >= diameter || !height || height > diameter - y)
        return (pxsys_rect_t){0};
    /* Pixel centres use the same doubled coordinates as display_contains_point.
     * The end of the band farthest from the equator determines its width. */
    uint32_t edge = minimum(y, diameter - y - height);
    int64_t dy = (int64_t)diameter - 2 * (int64_t)edge - 1;
    int64_t chord_squared = (int64_t)diameter * diameter - dy * dy;
    uint32_t lo = 0, hi = diameter / 2;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        int64_t dx = (int64_t)diameter - 2 * (int64_t)mid - 1;
        if (dx * dx <= chord_squared) hi = mid;
        else lo = mid + 1;
    }
    lo += minimum(padding, (diameter - 2 * lo - 1) / 2);
    return (pxsys_rect_t){(int32_t)lo, (int32_t)y, diameter - 2 * lo, height};
}

pxsys_status_t pxsys_reference_layout_compute(
    const pxsys_display_profile_t* display,
    pxsys_reference_layout_t* output) {
    pxsys_rect_t safe;
    uint32_t shortest;
    uint32_t status_height;
    uint32_t navigation_height;
    uint32_t usable_width;
    uint32_t columns;
    if (output == NULL ||
        pxsys_display_content_rect(display, &safe) != PXSYS_STATUS_OK)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    memset(output, 0, sizeof(*output));
    output->struct_size = sizeof(*output);
    output->viewport.width = display->width;
    output->viewport.height = display->height;

    if (display->shape == PXSYS_DISPLAY_SHAPE_CIRCLE &&
        display->safe_insets.top == 0 && display->safe_insets.right == 0 &&
        display->safe_insets.bottom == 0 && display->safe_insets.left == 0) {
        uint32_t diameter = minimum(display->width, display->height);
        uint32_t square = (uint32_t)((uint64_t)diameter * 707u / 1000u);
        safe.x = (int32_t)((display->width - square) / 2u);
        safe.y = (int32_t)((display->height - square) / 2u);
        safe.width = square;
        safe.height = square;
    }
    /* Some boards publish the inscribed square for rectangular application
     * windows. The shell can use the surrounding arcs for individual rows.
     * Respect custom reservations and cutouts on other profiles. */
    if (display->shape == PXSYS_DISPLAY_SHAPE_CIRCLE &&
        display->width == display->height && display->width >= 128 && !display->cutout_count) {
        uint32_t inset = (display->width - (uint32_t)((uint64_t)display->width * 707 / 1000)) / 2;
        const pxsys_insets_t i = display->safe_insets;
        output->round_bands = i.top == i.left && i.top == i.bottom && i.top == i.right &&
                              (i.top == 0 || i.top == inset);
    }
    output->safe_area = safe;
    shortest = minimum(safe.width, safe.height);
    /* Use the same scale as the controls when checking what fits. */
    if (shortest <= pxsys_reference_display_scale_px(display, 240u)) {
        output->size_class = PXSYS_UI_SIZE_COMPACT;
        output->outer_padding = 8;
        output->item_gap = 8;
        output->tile_min_width = 118;
        status_height = 20;
        navigation_height = 30;
    } else if (shortest <= pxsys_reference_display_scale_px(display, 480u)) {
        output->size_class = PXSYS_UI_SIZE_REGULAR;
        output->outer_padding = 12;
        output->item_gap = 10;
        output->tile_min_width = 150;
        status_height = 24;
        navigation_height = 38;
    } else {
        output->size_class = PXSYS_UI_SIZE_EXPANDED;
        output->outer_padding = 16;
        output->item_gap = 12;
        output->tile_min_width = 180;
        status_height = 28;
        navigation_height = 44;
    }
    status_height = pxsys_reference_display_scale_px(display, (uint16_t)status_height);
    navigation_height = pxsys_reference_display_scale_px(display, (uint16_t)navigation_height);
    output->outer_padding = pxsys_reference_display_scale_px(display, output->outer_padding);
    output->item_gap = pxsys_reference_display_scale_px(display, output->item_gap);
    output->tile_min_width = pxsys_reference_display_scale_px(display, output->tile_min_width);
    if (status_height + navigation_height + 1u >= safe.height) {
        status_height = minimum(status_height, safe.height / 5u);
        navigation_height = minimum(navigation_height, safe.height / 4u);
    }
    /* Chrome backgrounds extend to the physical display edges. Only their
     * content and the application interaction area are constrained by safe. */
    output->status_bar = output->viewport;
    output->status_bar.height = (uint32_t)safe.y + status_height;
    output->navigation_bar = output->viewport;
    output->navigation_bar.y = safe.y + (int32_t)safe.height -
                               (int32_t)navigation_height;
    output->navigation_bar.height = display->height -
                                    (uint32_t)output->navigation_bar.y;
    if (output->round_bands) {
        output->status_bar.height = display->height / 20 + status_height;
        output->navigation_bar.height = display->height / 18 + navigation_height;
        output->navigation_bar.y = display->height - output->navigation_bar.height;
    }
    output->content = safe;
    output->content.y += (int32_t)status_height;
    output->content.height -= status_height + navigation_height;
    /* Horizontal padding protects rounded edges. Vertical padding can be
     * tighter because status/navigation geometry already protects those
     * edges, which matters on short embedded displays. */
    output->content = inset_rect(output->content, output->outer_padding,
                                 output->outer_padding / 2u);

    usable_width = output->content.width + output->item_gap;
    columns = usable_width / (output->tile_min_width + output->item_gap);
    if (columns == 0) columns = 1;
    if (columns > 6) columns = 6;
    if (display->shape == PXSYS_DISPLAY_SHAPE_CIRCLE && columns > 2) columns = 2;
    output->grid_columns = (uint8_t)columns;
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_reference_layout_status_content_rect(
    const pxsys_display_profile_t* display,
    const pxsys_reference_layout_t* layout, uint32_t content_height,
    pxsys_rect_t* output) {
    int32_t center_y;
    int32_t top;
    int32_t bottom;
    int32_t left;
    int32_t right;
    if (display == NULL || layout == NULL || output == NULL ||
        content_height == 0 || content_height > layout->status_bar.height ||
        pxsys_display_profile_validate(display) != PXSYS_STATUS_OK ||
        layout->viewport.width != display->width ||
        layout->viewport.height != display->height)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (layout->round_bands) {
        uint32_t crown = display->height / 20;
        uint32_t center = (crown + layout->status_bar.height) / 2;
        uint32_t y = center - content_height / 2;
        *output = pxsys_reference_circle_band(display->width, y, content_height, 0);
        return PXSYS_STATUS_OK;
    }
    center_y = layout->safe_area.y +
               ((int32_t)layout->status_bar.height - layout->safe_area.y) / 2;
    top = center_y - (int32_t)content_height / 2;
    bottom = top + (int32_t)content_height - 1;
    left = layout->safe_area.x;
    right = left + (int32_t)layout->safe_area.width;
    if (top < 0 || bottom >= (int32_t)display->height)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    while (left < right &&
           (!pxsys_display_contains_point(display, left, top) ||
            !pxsys_display_contains_point(display, left, bottom)))
        ++left;
    while (right > left &&
           (!pxsys_display_contains_point(display, right - 1, top) ||
            !pxsys_display_contains_point(display, right - 1, bottom)))
        --right;
    if (left == right) return PXSYS_STATUS_NOT_FOUND;
    output->x = left;
    output->y = top;
    output->width = (uint32_t)(right - left);
    output->height = content_height;
    return PXSYS_STATUS_OK;
}

uint32_t pxsys_reference_layout_gesture_strip_height(
    pxsys_ui_size_class_t size_class) {
    return size_class == PXSYS_UI_SIZE_COMPACT
               ? 20u
               : size_class == PXSYS_UI_SIZE_REGULAR ? 24u : 28u;
}

uint32_t pxsys_reference_layout_back_gesture_width(void) { return 8u; }

uint32_t pxsys_reference_layout_back_gesture_inset(const pxsys_reference_layout_t* layout,
                                                   uint32_t edge_width) {
    /* Round apps use the arcs outside the inscribed square. Keep Back
     * reachable at the left edge without covering those interactive rows. */
    if (layout->round_bands) {
        uint32_t strip = pxsys_reference_layout_gesture_strip_height(layout->size_class);
        return edge_width > strip ? edge_width : strip;
    }
    return edge_width + (uint32_t)layout->safe_area.x;
}

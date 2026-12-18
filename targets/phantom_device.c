#include "phantom_reality.h"
#include <math.h>
#include <string.h>

static uint16_t clamp_columns(unsigned value) {
    if (value < 1u) return 1u;
    if (value > 10u) return 10u;
    return (uint16_t)value;
}

int vn_device_profile(vn_device_class_t device, uint16_t width, uint16_t height,
                      vn_device_profile_t *profile) {
    if (!profile || device < VN_DEVICE_PHONE || device >= VN_DEVICE_CLASS_COUNT ||
        width == 0 || height == 0) return -1;
    memset(profile, 0, sizeof(*profile));
    switch (device) {
    case VN_DEVICE_PHONE:
        profile->grid_columns = clamp_columns(width >= 900u ? 3u : (width >= 560u ? 2u : 1u));
        profile->minimum_target_px = 48;
        profile->safe_inset_x = width >= 800u ? 24u : 14u;
        profile->safe_inset_y = height >= 800u ? 20u : 12u;
        profile->prefer_grid = (uint8_t)(width >= 560u);
        profile->prefer_dpad_focus = 0;
        profile->input_mask = VN_INPUT_MASK(VN_INPUT_TOUCH) | VN_INPUT_MASK(VN_INPUT_MOUSE) |
                              VN_INPUT_MASK(VN_INPUT_KEYBOARD) | VN_INPUT_MASK(VN_INPUT_GAMEPAD);
        break;
    case VN_DEVICE_TABLET:
        profile->grid_columns = clamp_columns(width >= 1400u ? 6u : (width >= 1000u ? 4u : 3u));
        profile->minimum_target_px = 48;
        profile->safe_inset_x = 24;
        profile->safe_inset_y = 24;
        profile->prefer_grid = 1;
        profile->prefer_dpad_focus = 0;
        profile->input_mask = VN_INPUT_MASK(VN_INPUT_TOUCH) | VN_INPUT_MASK(VN_INPUT_MOUSE) |
                              VN_INPUT_MASK(VN_INPUT_KEYBOARD) | VN_INPUT_MASK(VN_INPUT_GAMEPAD);
        break;
    case VN_DEVICE_PC_LAPTOP:
        profile->grid_columns = clamp_columns(width >= 1800u ? 8u : (width >= 1200u ? 6u : 4u));
        profile->minimum_target_px = 32;
        profile->safe_inset_x = 8;
        profile->safe_inset_y = 8;
        profile->prefer_grid = 1;
        profile->prefer_dpad_focus = 1;
        profile->input_mask = VN_INPUT_MASK(VN_INPUT_TOUCH) | VN_INPUT_MASK(VN_INPUT_MOUSE) |
                              VN_INPUT_MASK(VN_INPUT_KEYBOARD) | VN_INPUT_MASK(VN_INPUT_GAMEPAD);
        break;
    case VN_DEVICE_ANDROID_TV_BOX:
        profile->grid_columns = clamp_columns(width >= 1800u ? 8u : (width >= 1200u ? 6u : 4u));
        profile->minimum_target_px = 56;
        profile->safe_inset_x = (uint16_t)(width / 20u);
        profile->safe_inset_y = (uint16_t)(height / 20u);
        profile->prefer_grid = 1;
        profile->prefer_dpad_focus = 1;
        profile->input_mask = VN_INPUT_MASK(VN_INPUT_MOUSE) | VN_INPUT_MASK(VN_INPUT_KEYBOARD) |
                              VN_INPUT_MASK(VN_INPUT_TV_DPAD) | VN_INPUT_MASK(VN_INPUT_GAMEPAD);
        break;
    case VN_DEVICE_SMART_TV:
        profile->grid_columns = clamp_columns(width >= 1800u ? 8u : (width >= 1200u ? 6u : 4u));
        profile->minimum_target_px = 60;
        profile->safe_inset_x = (uint16_t)(width / 18u);
        profile->safe_inset_y = (uint16_t)(height / 18u);
        profile->prefer_grid = 1;
        profile->prefer_dpad_focus = 1;
        profile->input_mask = VN_INPUT_MASK(VN_INPUT_MOUSE) | VN_INPUT_MASK(VN_INPUT_KEYBOARD) |
                              VN_INPUT_MASK(VN_INPUT_TV_DPAD) | VN_INPUT_MASK(VN_INPUT_GAMEPAD);
        break;
    case VN_DEVICE_HANDHELD_CONSOLE:
        profile->grid_columns = clamp_columns(width >= 1100u ? 4u : 3u);
        profile->minimum_target_px = 42;
        profile->safe_inset_x = 14;
        profile->safe_inset_y = 14;
        profile->prefer_grid = 1;
        profile->prefer_dpad_focus = 1;
        profile->input_mask = VN_INPUT_MASK(VN_INPUT_TOUCH) | VN_INPUT_MASK(VN_INPUT_KEYBOARD) |
                              VN_INPUT_MASK(VN_INPUT_TV_DPAD) | VN_INPUT_MASK(VN_INPUT_GAMEPAD);
        break;
    case VN_DEVICE_EMBEDDED_SMART_DISPLAY:
        profile->grid_columns = clamp_columns(width >= 900u ? 3u : 2u);
        profile->minimum_target_px = 44;
        profile->safe_inset_x = 18;
        profile->safe_inset_y = 18;
        profile->prefer_grid = 1;
        profile->prefer_dpad_focus = 0;
        profile->input_mask = VN_INPUT_MASK(VN_INPUT_TOUCH) | VN_INPUT_MASK(VN_INPUT_KEYBOARD) |
                              VN_INPUT_MASK(VN_INPUT_TV_DPAD);
        break;
    default:
        return -1;
    }
    return 0;
}

static int node_has_children(const ui_tree_t *tree, int id) {
    return tree->nodes[id].first_child >= 0;
}

int vn_layout_adapt_tree(ui_tree_t *tree, int root, vn_device_class_t device,
                         float width, float height) {
    if (!tree || tree->count <= 0 || tree->count > VN_UI_MAX_NODES || root < 0 || root >= tree->count ||
        !isfinite(width) || !isfinite(height) || width <= 0.0f || height <= 0.0f ||
        width > 65535.0f || height > 65535.0f) return -1;
    vn_device_profile_t profile;
    uint16_t iw = (uint16_t)lrintf(width), ih = (uint16_t)lrintf(height);
    if (iw == 0 || ih == 0 || vn_device_profile(device, iw, ih, &profile) != 0) return -1;

    ui_node_t *r = &tree->nodes[root];
    r->width = width;
    r->height = height;
    float safe = (float)(profile.safe_inset_x > profile.safe_inset_y ? profile.safe_inset_x : profile.safe_inset_y);
    if (r->padding < safe) r->padding = safe;
    if (r->display == UI_GRID) r->grid_cols = (uint8_t)profile.grid_columns;
    else if (device == VN_DEVICE_PHONE && width < height && r->display == UI_FLEX_ROW)
        r->display = UI_FLEX_COL;
    else if (profile.prefer_grid && profile.grid_columns >= 4u && r->display == UI_FLEX_ROW) {
        int children = 0;
        for (int c = r->first_child; c >= 0 && children <= VN_UI_MAX_NODES; c = tree->nodes[c].next_sibling) children++;
        if (children >= (int)profile.grid_columns) {
            r->display = UI_GRID;
            r->grid_cols = (uint8_t)profile.grid_columns;
        }
    }

    for (int i = 0; i < tree->count; i++) {
        ui_node_t *n = &tree->nodes[i];
        if (n->display == UI_GRID) n->grid_cols = (uint8_t)profile.grid_columns;
        if (!node_has_children(tree, i)) {
            float min_target = (float)profile.minimum_target_px;
            if (n->min_w < min_target) n->min_w = min_target;
            if (n->min_h < min_target) n->min_h = min_target;
        }
    }
    ui_layout_solve(tree, root, width, height);
    return 0;
}

static vn_ui_event_type_t key_event(uint16_t code, vn_input_type_t input) {
    if (code == VN_GAMEPAD_DPAD_LEFT || code == 37u || code == 21u || code == 0x50u ||
        (input == VN_INPUT_KEYBOARD && (code == 'a' || code == 'A'))) return VN_UI_EVENT_NAV_LEFT;
    if (code == VN_GAMEPAD_DPAD_RIGHT || code == 39u || code == 22u || code == 0x4fu ||
        (input == VN_INPUT_KEYBOARD && (code == 'd' || code == 'D'))) return VN_UI_EVENT_NAV_RIGHT;
    if (code == VN_GAMEPAD_DPAD_UP || code == 38u || code == 19u || code == 0x52u ||
        (input == VN_INPUT_KEYBOARD && (code == 'w' || code == 'W'))) return VN_UI_EVENT_NAV_UP;
    if (code == VN_GAMEPAD_DPAD_DOWN || code == 40u || code == 20u || code == 0x51u ||
        (input == VN_INPUT_KEYBOARD && (code == 's' || code == 'S'))) return VN_UI_EVENT_NAV_DOWN;
    if (code == VN_GAMEPAD_BUTTON_A || code == VN_KEYCODE_ENTER || code == VN_KEYCODE_SPACE || code == 23u)
        return VN_UI_EVENT_ACTIVATE;
    if (code == VN_GAMEPAD_BUTTON_B || code == VN_KEYCODE_ESCAPE || code == VN_KEYCODE_BACKSPACE || code == 4u)
        return VN_UI_EVENT_BACK;
    return VN_UI_EVENT_NONE;
}

int vn_input_route(vn_device_class_t device, vn_input_type_t input,
                   vn_input_action_t action, uint16_t code, int16_t x, int16_t y,
                   int8_t axis_x, int8_t axis_y, vn_ui_event_t *event) {
    if (!event) return -1;
    memset(event, 0, sizeof(*event));
    if (device < VN_DEVICE_PHONE || device >= VN_DEVICE_CLASS_COUNT ||
        input < VN_INPUT_TOUCH || input > VN_INPUT_GAMEPAD ||
        action < VN_ACTION_MOVE || action > VN_ACTION_AXIS) return -1;
    vn_device_profile_t profile;
    if (vn_device_profile(device, 1920u, 1080u, &profile) != 0) return -1;
    if ((profile.input_mask & VN_INPUT_MASK(input)) == 0) return 0;

    event->x = x;
    event->y = y;
    event->axis_x = axis_x;
    event->axis_y = axis_y;
    if (input == VN_INPUT_TOUCH || input == VN_INPUT_MOUSE) {
        if (action == VN_ACTION_AXIS) event->type = VN_UI_EVENT_SCROLL;
        else if (action == VN_ACTION_UP && (input == VN_INPUT_TOUCH || code == 1u)) event->type = VN_UI_EVENT_ACTIVATE;
        else if (action == VN_ACTION_MOVE || action == VN_ACTION_DOWN || action == VN_ACTION_UP)
            event->type = VN_UI_EVENT_POINTER;
    } else if (action == VN_ACTION_AXIS && (input == VN_INPUT_GAMEPAD || input == VN_INPUT_TV_DPAD)) {
        int ax = axis_x, ay = axis_y;
        int absx = ax < 0 ? -ax : ax, absy = ay < 0 ? -ay : ay;
        if (absx >= 64 || absy >= 64) {
            if (absx >= absy) event->type = ax < 0 ? VN_UI_EVENT_NAV_LEFT : VN_UI_EVENT_NAV_RIGHT;
            else event->type = ay < 0 ? VN_UI_EVENT_NAV_UP : VN_UI_EVENT_NAV_DOWN;
        }
    } else if (action == VN_ACTION_DOWN) {
        event->type = key_event(code, input);
    }
    if (event->type == VN_UI_EVENT_NONE) return 0;
    event->consumed = 1;
    return 1;
}

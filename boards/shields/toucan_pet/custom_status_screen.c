#include <string.h>

#include <zephyr/kernel.h>
#include <lvgl.h>
#include <zmk/behavior.h>
#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/keymap.h>
#include <zmk/matrix.h>
#include <zmk/physical_layouts.h>

#include "widgets/sleep.h"
#include "assets/custom_fonts.h"

LV_IMG_DECLARE(toucan128);
LV_IMG_DECLARE(sleep_icon);
LV_IMG_DECLARE(hood);
LV_IMG_DECLARE(dice20);
LV_IMG_DECLARE(gamepad);
LV_IMG_DECLARE(calculator);

static lv_obj_t *screen_img;
static lv_obj_t *sleep_label;
static lv_obj_t *active_label;

/* Layer state is only tracked on the split central (zmk_keymap_highest_layer_active()
 * and zmk_layer_state_changed live in src/keymap.c, which is compiled out on
 * peripherals). The display is on the left peripheral, so track the layers that
 * matter locally from position_state_changed events, using a DT copy of the
 * keymap table. This only sees presses on this half; layer keys on the other
 * half won't update the picture until the next local press. */
#define DT_DRV_COMPAT zmk_keymap

#define PET_LAYER(node)                                                                            \
    {COND_CODE_1(DT_NODE_HAS_PROP(node, bindings),                                                 \
                 (LISTIFY(DT_PROP_LEN(node, bindings), ZMK_KEYMAP_EXTRACT_BINDING, (, ), node)),   \
                 ())}

static const struct zmk_behavior_binding pet_keymap[ZMK_KEYMAP_LAYERS_LEN][ZMK_KEYMAP_LEN] = {
    COND_CODE_1(IS_ENABLED(CONFIG_ZMK_STUDIO),
                (DT_INST_FOREACH_CHILD_SEP(0, PET_LAYER, (, ))),
                (DT_INST_FOREACH_CHILD_STATUS_OKAY_SEP(0, PET_LAYER, (, )))),
    (0)};

static uint32_t pet_layer_mask;
static uint8_t pet_default_layer;

static uint8_t pet_highest_layer(void) {
    for (int layer_idx = ZMK_KEYMAP_LAYERS_LEN - 1; layer_idx >= pet_default_layer; layer_idx--) {
        if (layer_idx == pet_default_layer || (pet_layer_mask & BIT(layer_idx))) {
            return layer_idx;
        }
    }
    return pet_default_layer;
}

static void update_layer_image(void) {
    if (screen_img == NULL) {
        return;
    }
    /* Highest active layer index: GAME=5, GAME_NUM=6, ROGUE=7, ROGUE_NUM=8.
     * All other layers (BASE, NUM, NAV, SYM, ADJ, ...) keep the toucan. */
    switch (pet_highest_layer()) {
    case 5: /* GAME */
        lv_img_set_src(screen_img, &gamepad);
        break;
    case 6: /* GAME_NUM */
        lv_img_set_src(screen_img, &calculator);
        break;
    case 7: /* ROGUE */
        lv_img_set_src(screen_img, &hood);
        break;
    case 8: /* ROGUE_NUM */
        lv_img_set_src(screen_img, &dice20);
        break;
    default:
        lv_img_set_src(screen_img, &toucan128);
        break;
    }
    lv_obj_center(screen_img);
}

static const struct zmk_behavior_binding *pet_binding_at(uint8_t layer, uint32_t position) {
    const uint32_t *pos_map;
    int map_len = zmk_physical_layouts_get_selected_to_stock_position_map(&pos_map);
    if (map_len < 0 || position >= (uint32_t)map_len) {
        return NULL;
    }
    uint32_t mapped_idx = pos_map[position];
    if (mapped_idx >= ZMK_KEYMAP_LEN) {
        return NULL;
    }
    return &pet_keymap[layer][mapped_idx];
}

static void pet_track_position(uint32_t position, bool pressed) {
    for (int layer_idx = ZMK_KEYMAP_LAYERS_LEN - 1; layer_idx >= pet_default_layer; layer_idx--) {
        if (layer_idx != pet_default_layer && !(pet_layer_mask & BIT(layer_idx))) {
            continue;
        }
        const struct zmk_behavior_binding *binding = pet_binding_at(layer_idx, position);
        if (binding == NULL) {
            return;
        }
        if (strcmp(binding->behavior_dev, "trans") == 0) {
            continue;
        }
        if (strcmp(binding->behavior_dev, "to") == 0) {
            if (pressed) {
                pet_default_layer = binding->param1;
                pet_layer_mask = 0;
            }
        } else if (strcmp(binding->behavior_dev, "tog") == 0) {
            if (pressed) {
                pet_layer_mask ^= BIT(binding->param1);
            }
        } else if (strcmp(binding->behavior_dev, "mo") == 0 ||
                   strcmp(binding->behavior_dev, "lt") == 0) {
            if (pressed) {
                pet_layer_mask |= BIT(binding->param1);
            } else {
                pet_layer_mask &= ~BIT(binding->param1);
            }
        }
        return;
    }
}

void setup_status_screen(lv_obj_t *screen) {
    lv_obj_set_style_border_width(screen, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(screen, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(screen, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);

    screen_img = lv_img_create(screen);
    update_layer_image();

    active_label = lv_label_create(screen);
    lv_label_set_text(active_label, "DONGLE MODE");
    lv_obj_set_style_text_font(active_label, &quinquefive_8, LV_PART_MAIN);
    lv_obj_set_style_text_color(active_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_align(active_label, LV_ALIGN_BOTTOM_MID, 0, -10);

    sleep_label = lv_label_create(screen);
    lv_label_set_text(sleep_label, "SLEEP");
    lv_obj_set_style_text_font(sleep_label, &quinquefive_8, LV_PART_MAIN);
    lv_obj_set_style_text_color(sleep_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_align(sleep_label, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_add_flag(sleep_label, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t *zmk_display_status_screen() {
    lv_obj_t *screen = lv_obj_create(NULL);
    setup_status_screen(screen);
    return screen;
}

static int display_activity_event_handler(const zmk_event_t *eh) {
    struct zmk_activity_state_changed *ev = as_zmk_activity_state_changed(eh);
    if (ev == NULL) {
        return -ENOTSUP;
    }

    switch (ev->state) {
    case ZMK_ACTIVITY_ACTIVE:
        set_sleep_screen_active(false);
        update_layer_image();
        lv_obj_add_flag(sleep_label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(active_label, LV_OBJ_FLAG_HIDDEN);
        break;
    case ZMK_ACTIVITY_SLEEP:
        set_sleep_screen_active(true);
        lv_img_set_src(screen_img, &sleep_icon);
        lv_obj_center(screen_img);
        lv_obj_add_flag(active_label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(sleep_label, LV_OBJ_FLAG_HIDDEN);
        lv_task_handler();
        lv_refr_now(NULL);
        break;
    default:
        break;
    }
    return 0;
}

static int display_position_event_handler(const zmk_event_t *eh) {
    struct zmk_position_state_changed *ev = as_zmk_position_state_changed(eh);
    if (ev == NULL || ev->source != ZMK_POSITION_STATE_CHANGE_SOURCE_LOCAL) {
        return -ENOTSUP;
    }
    pet_track_position(ev->position, ev->state);
    if (screen_img != NULL && !is_sleep_screen_active()) {
        update_layer_image();
    }
    return 0;
}

ZMK_LISTENER(toucan_pet_display, display_activity_event_handler);
ZMK_SUBSCRIPTION(toucan_pet_display, zmk_activity_state_changed);

ZMK_LISTENER(toucan_pet_position_display, display_position_event_handler);
ZMK_SUBSCRIPTION(toucan_pet_position_display, zmk_position_state_changed);

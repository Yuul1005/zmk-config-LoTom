/*
 * Extend the auto mouse layer after a mouse key is pressed.
 *
 * The auto mouse layer is driven by mouse_runtime_input_processor
 * (zmk-module-runtime-input-processor). It leaves the layer shortly after the
 * trackball stops, so a mouse click right after moving the ball would be cut
 * off. This keeps the layer while a mouse key is held and for
 * CONFIG_LOTOM_MOUSE_KEY_EXTEND_MS after the last one is released.
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/input/input.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/logging/log.h>

#include <zmk/behavior.h>
#include <zmk/event_manager.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/keymap.h>
#include <zmk/pointing/input_processor_runtime.h>

LOG_MODULE_REGISTER(lotom_mouse_key_extend, CONFIG_ZMK_LOG_LEVEL);

#define PROCESSOR_NODE DT_NODELABEL(mouse_runtime_input_processor)
#define MKP_NODE DT_NODELABEL(mkp)
#define TRANS_NODE DT_NODELABEL(trans)

BUILD_ASSERT(DT_NODE_HAS_STATUS(PROCESSOR_NODE, okay),
             "mouse_runtime_input_processor is required");

static const struct device *const processor = DEVICE_DT_GET(PROCESSOR_NODE);

static atomic_t held_buttons;
static atomic_t extending;
static atomic_t last_motion_ms;

static void end_extension(void) {
    if (atomic_cas(&extending, 1, 0)) {
        LOG_DBG("mouse key extension ended");
        zmk_input_processor_runtime_temp_layer_keep_active(processor, false);
    }
}

static void end_work_handler(struct k_work *work) {
    if (atomic_get(&held_buttons) > 0) {
        return;
    }

    /* Keep the layer while the trackball is still being used. */
    int64_t since_motion = (int64_t)(uint32_t)k_uptime_get_32() - (uint32_t)atomic_get(&last_motion_ms);
    if (since_motion >= 0 && since_motion < CONFIG_LOTOM_MOUSE_KEY_EXTEND_IDLE_MS) {
        k_work_reschedule(k_work_delayable_from_work(work),
                          K_MSEC(CONFIG_LOTOM_MOUSE_KEY_EXTEND_IDLE_MS - since_motion));
        return;
    }

    end_extension();
}

static K_WORK_DELAYABLE_DEFINE(end_work, end_work_handler);

/* Mouse key (&mkp) presses and releases. */
static void mkp_input_cb(struct input_event *evt, void *user_data) {
    ARG_UNUSED(user_data);

    if (evt->type != INPUT_EV_KEY) {
        return;
    }

    if (evt->value) {
        atomic_inc(&held_buttons);
        k_work_cancel_delayable(&end_work);
        atomic_set(&extending, 1);
        zmk_input_processor_runtime_temp_layer_keep_active(processor, true);
    } else {
        if (atomic_dec(&held_buttons) <= 1) {
            atomic_set(&held_buttons, 0);
            k_work_reschedule(&end_work, K_MSEC(CONFIG_LOTOM_MOUSE_KEY_EXTEND_MS));
        }
    }
}

INPUT_CALLBACK_DEFINE(DEVICE_DT_GET(MKP_NODE), mkp_input_cb, NULL);

/* Trackball movement from any input device (including the split relay). */
static void motion_input_cb(struct input_event *evt, void *user_data) {
    ARG_UNUSED(user_data);

    if (evt->type == INPUT_EV_REL && evt->value != 0) {
        atomic_set(&last_motion_ms, (atomic_val_t)k_uptime_get_32());
    }
}

INPUT_CALLBACK_DEFINE(NULL, motion_input_cb, NULL);

/* A key that is transparent on the mouse layer ends the extension at once. */
static int position_listener(const zmk_event_t *eh) {
    const struct zmk_position_state_changed *ev = as_zmk_position_state_changed(eh);

    if (ev == NULL || !ev->state || !atomic_get(&extending) ||
        atomic_get(&held_buttons) > 0) {
        return ZMK_EV_EVENT_BUBBLE;
    }

    const struct zmk_behavior_binding *binding =
        zmk_keymap_get_layer_binding_at_idx(CONFIG_LOTOM_MOUSE_KEY_EXTEND_LAYER, ev->position);
    if (binding != NULL &&
        zmk_behavior_get_binding(binding->behavior_dev) != DEVICE_DT_GET(TRANS_NODE)) {
        /* Mouse keys and modifiers on the mouse layer keep it. */
        return ZMK_EV_EVENT_BUBBLE;
    }

    k_work_cancel_delayable(&end_work);
    end_extension();
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(lotom_mouse_key_extend, position_listener);
ZMK_SUBSCRIPTION(lotom_mouse_key_extend, zmk_position_state_changed);

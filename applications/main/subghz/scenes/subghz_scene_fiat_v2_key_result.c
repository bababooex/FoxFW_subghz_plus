#include "../subghz_i.h"
#include "../helpers/subghz_txrx_i.h"
#include <loader/loader.h>
#include <storage/storage.h>

void subghz_blank_transition_draw_cb(Canvas* canvas, void* ctx);

#define SUBGHZ_HITAG2_HELL_FAP_PATH EXT_PATH("apps/System/Includes/fox_hitag2_hell.fap")

/*
 * Fiat V2's Hitag2 key search has no expensive dimension to sweep on a background
 * thread (unlike Fiat V1, which must brute the epoch per key): fiat_v2.c already checks
 * all known keys x 4 IV combos synchronously at decode time and writes "Hitag2 Key" to
 * the file the moment it finds one. So this scene mostly only shows that result - except
 * when no known key matched, where the real next step (as for Fiat V1) is the actual
 * Hitag2 cryptanalytic attack in fox_hitag2_hell, not more guessing.
 */

static void subghz_scene_fiat_v2_key_result_widget_callback(
    GuiButtonType result,
    InputType type,
    void* context) {
    SubGhz* subghz = context;
    if(type == InputTypeShort) {
        view_dispatcher_send_custom_event(subghz->view_dispatcher, result);
    }
}

void subghz_scene_fiat_v2_key_result_on_enter(void* context) {
    SubGhz* subghz = context;
    FlipperFormat* fff = subghz_txrx_get_fff_data(subghz->txrx);

    uint8_t key[6] = {0};
    bool found = fff && flipper_format_rewind(fff) &&
                 flipper_format_read_hex(fff, "Hitag2 Key", key, sizeof(key));

    widget_reset(subghz->widget);
    if(found) {
        FuriString* str = furi_string_alloc_printf(
            "\e#Key Recovered!\e#\n"
            "%02X %02X %02X %02X %02X %02X",
            key[0],
            key[1],
            key[2],
            key[3],
            key[4],
            key[5]);
        widget_add_text_box_element(
            subghz->widget, 0, 0, 128, 42, AlignCenter, AlignTop, furi_string_get_cstr(str), true);
        furi_string_free(str);
        widget_add_button_element(
            subghz->widget,
            GuiButtonTypeRight,
            "OK",
            subghz_scene_fiat_v2_key_result_widget_callback,
            subghz);
    } else {
        widget_add_text_box_element(
            subghz->widget,
            0,
            0,
            128,
            44,
            AlignCenter,
            AlignTop,
            "\e#No Key Found\e#\nNot among the known\nkeys checked at decode\ntime.",
            true);

        Storage* storage = furi_record_open(RECORD_STORAGE);
        bool has_hitag2_hell = storage_file_exists(storage, SUBGHZ_HITAG2_HELL_FAP_PATH);
        furi_record_close(RECORD_STORAGE);
        if(has_hitag2_hell) {
            widget_add_button_element(
                subghz->widget,
                GuiButtonTypeLeft,
                "Hitag2Hell",
                subghz_scene_fiat_v2_key_result_widget_callback,
                subghz);
        }
        widget_add_button_element(
            subghz->widget,
            GuiButtonTypeRight,
            "OK",
            subghz_scene_fiat_v2_key_result_widget_callback,
            subghz);
    }
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewIdWidget);
}

bool subghz_scene_fiat_v2_key_result_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == GuiButtonTypeRight) {
        scene_manager_next_scene(subghz->scene_manager, SubGhzSceneTransmitter);
        return true;
    }
    if(event.event == GuiButtonTypeLeft) {
        /* Same launch pattern as subghz_scene_fiat_v1_key_method.c's Hitag2Hell entry:
         * hand the app our already-saved capture and exit this app. */
        if(!subghz->blank_transition_viewport) {
            subghz->blank_transition_viewport = view_port_alloc();
            view_port_draw_callback_set(
                subghz->blank_transition_viewport, subghz_blank_transition_draw_cb, NULL);
            gui_add_view_port(subghz->gui, subghz->blank_transition_viewport, GuiLayerFullscreen);
            view_port_update(subghz->blank_transition_viewport);
        }

        Loader* loader = furi_record_open(RECORD_LOADER);
        loader_enqueue_launch(
            loader,
            SUBGHZ_HITAG2_HELL_FAP_PATH,
            furi_string_get_cstr(subghz->file_path),
            LoaderDeferredLaunchFlagNone);
        furi_record_close(RECORD_LOADER);

        scene_manager_stop(subghz->scene_manager);
        view_dispatcher_stop(subghz->view_dispatcher);
        return true;
    }
    return false;
}

void subghz_scene_fiat_v2_key_result_on_exit(void* context) {
    SubGhz* subghz = context;
    widget_reset(subghz->widget);
}

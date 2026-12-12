/* decode_siemens_5wy72xx.fal : SD get_string for siemens_5wy72xx (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/siemens_5wy72xx.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/toolbox/manchester_decoder.h>

#define SIEMENS_PAYLOAD_BYTES 12u

/* mirrors lib/subghz/protocols/siemens_5wy72xx.c's struct layout */
struct SubGhzProtocolDecoderSiemens5wy72xx {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    ManchesterState manchester_state;
    uint16_t sync_window;
    bool have_sync;
    uint8_t buf[SIEMENS_PAYLOAD_BYTES];
    uint8_t bit_count;
    uint8_t encrypted[4];
};

static const char* const siemens_5wy72xx_buttons[6] = {
    "Lock", "Unlock", "Trunk", "Panic", "Left Door", "Right Door"};

static void siemens_5wy72xx_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderSiemens5wy72xx* instance = input->decoder;
    FuriString* btn_str = furi_string_alloc();
    uint8_t btn = instance->generic.btn;
    furi_string_cat_str(btn_str, "[");
    bool first = true;
    for(int i = 0; i < 6; i++) {
        if(btn & (1u << i)) {
            if(!first) furi_string_cat_str(btn_str, "; ");
            furi_string_cat_str(btn_str, siemens_5wy72xx_buttons[i]);
            first = false;
        }
    }
    furi_string_cat_str(btn_str, "]");
    furi_string_cat_printf(
        output,
        "%s 96bit\r\n"
        "Id:%08lX Btn:%02X %s\r\n"
        "Cnt:%04lX\r\n"
        "Enc:%02X%02X%02X%02X (not decrypted)\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        instance->generic.btn,
        furi_string_get_cstr(btn_str),
        (unsigned long)instance->generic.cnt,
        instance->encrypted[0],
        instance->encrypted[1],
        instance->encrypted[2],
        instance->encrypted[3]);
    furi_string_free(btn_str);
}

static const SubGhzDecodeEntry decode_siemens_5wy72xx_items[] = {
    {.name = SUBGHZ_PROTOCOL_SIEMENS_5WY72XX_NAME, .get_string = siemens_5wy72xx_decode},
};
static const SubGhzDecodeRegistry decode_siemens_5wy72xx_registry = {
    .items = decode_siemens_5wy72xx_items,
    .size = COUNT_OF(decode_siemens_5wy72xx_items),
};
static const FlipperAppPluginDescriptor decode_siemens_5wy72xx_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_siemens_5wy72xx_registry};
const FlipperAppPluginDescriptor* decode_siemens_5wy72xx_ep(void) {
    return &decode_siemens_5wy72xx_descriptor;
}

/* decode_honda_kr5v2x1x.fal : SD get_string for honda_kr5v2x1x (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/honda_kr5v2x1x.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/toolbox/manchester_decoder.h>

#define HONDA_KR5_FRAME_BYTES 15u /* 120 bits */

/* mirrors lib/subghz/protocols/honda_kr5v2x1x.c's struct SubGhzProtocolDecoderHondaKr5v2x1x layout */
typedef struct SubGhzProtocolDecoderHondaKr5v2x1x {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    ManchesterState manchester_state;
    uint32_t window;
    uint8_t frame[HONDA_KR5_FRAME_BYTES];
    uint8_t count;
} SubGhzProtocolDecoderHondaKr5v2x1x;

static const char* honda_kr5_event_name(uint8_t code) {
    switch(code) {
    case 0x21:
        return "Lock";
    case 0x22:
        return "Unlock";
    case 0x24:
        return "Trunk";
    case 0x27:
        return "Emergency";
    case 0x2D:
        return "RemoteStart";
    default:
        return "?";
    }
}

static void honda_kr5v2x1x_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderHondaKr5v2x1x* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 120bit (UNVALIDATED - no real\r\n"
        "capture exists anywhere)\r\n"
        "Id:%08lX Btn:%02X %s Cnt:%06lX\r\n"
        "Rolling:%08lX cipher unknown\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        instance->generic.btn,
        honda_kr5_event_name(instance->generic.btn),
        (unsigned long)instance->generic.cnt,
        (unsigned long)instance->generic.data);
}

static const SubGhzDecodeEntry decode_honda_kr5v2x1x_items[] = {
    {.name = SUBGHZ_PROTOCOL_HONDA_KR5V2X1X_NAME, .get_string = honda_kr5v2x1x_decode},
};
static const SubGhzDecodeRegistry decode_honda_kr5v2x1x_registry = {
    .items = decode_honda_kr5v2x1x_items,
    .size = COUNT_OF(decode_honda_kr5v2x1x_items),
};
static const FlipperAppPluginDescriptor decode_honda_kr5v2x1x_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_honda_kr5v2x1x_registry};
const FlipperAppPluginDescriptor* decode_honda_kr5v2x1x_ep(void) {
    return &decode_honda_kr5v2x1x_descriptor;
}

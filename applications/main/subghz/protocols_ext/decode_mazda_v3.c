/* decode_mazda_v3.fal : SD get_string for mazda_v3 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/mazda_v3.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define MAZDA_V3_BYTES 9u

/* mirrors lib/subghz/protocols/mazda_v3.c's struct SubGhzProtocolDecoderMazdaV3 layout */
typedef struct SubGhzProtocolDecoderMazdaV3 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint8_t pkt[MAZDA_V3_BYTES];
    bool valid;
} SubGhzProtocolDecoderMazdaV3;

static void mazda_v3_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderMazdaV3* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s\r\n"
        "(EXPERIMENTAL / unverified)\r\n"
        "Hop:%08lX\r\n"
        "Serial:%06lX Cnt:%02lX\r\n"
        "Btn:%01X Checksum: %s\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.data,
        (unsigned long)instance->generic.serial,
        (unsigned long)instance->generic.cnt,
        instance->generic.btn,
        instance->valid ? "OK" : "FAIL");
}

static const SubGhzDecodeEntry decode_mazda_v3_items[] = {
    {.name = SUBGHZ_PROTOCOL_MAZDA_V3_NAME, .get_string = mazda_v3_decode},
};
static const SubGhzDecodeRegistry decode_mazda_v3_registry = {
    .items = decode_mazda_v3_items,
    .size = COUNT_OF(decode_mazda_v3_items),
};
static const FlipperAppPluginDescriptor decode_mazda_v3_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_mazda_v3_registry};
const FlipperAppPluginDescriptor* decode_mazda_v3_ep(void) {
    return &decode_mazda_v3_descriptor;
}

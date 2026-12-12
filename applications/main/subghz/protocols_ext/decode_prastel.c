/* decode_prastel.fal : SD get_string for prastel (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/prastel.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* mirrors lib/subghz/protocols/prastel.c's struct SubGhzProtocolDecoderPrastel layout */
typedef struct SubGhzProtocolDecoderPrastel {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
} SubGhzProtocolDecoderPrastel;

static void prastel_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderPrastel* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s %dbit\r\n"
        "Key:%011llX\r\n"
        "Sn:%08lX\r\n"
        "Btn:%01X\r\n"
        "Cnt:%04lX\r\n",
        instance->generic.protocol_name,
        instance->generic.data_count_bit,
        instance->generic.data & 0x3FFFFFFFFFFULL,
        instance->generic.serial,
        instance->generic.btn,
        instance->generic.cnt);
}

static const SubGhzDecodeEntry decode_prastel_items[] = {
    {.name = SUBGHZ_PROTOCOL_PRASTEL_NAME, .get_string = prastel_decode},
};
static const SubGhzDecodeRegistry decode_prastel_registry = {
    .items = decode_prastel_items,
    .size = COUNT_OF(decode_prastel_items),
};
static const FlipperAppPluginDescriptor decode_prastel_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_prastel_registry};
const FlipperAppPluginDescriptor* decode_prastel_ep(void) {
    return &decode_prastel_descriptor;
}

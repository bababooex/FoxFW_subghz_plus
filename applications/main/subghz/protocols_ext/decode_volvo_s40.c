/* decode_volvo_s40.fal : SD get_string for volvo_s40 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/volvo_s40.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* mirrors lib/subghz/protocols/volvo_s40.c's struct layout */
struct SubGhzProtocolDecoderVolvoS40 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    size_t pairs;
};

static void volvo_s40_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderVolvoS40* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 64bit\r\n"
        "Key:%016llX\r\n"
        "Id:%08lX Cnt:%02lX\r\n"
        "p5p6:%04lX (unknown, no button ID)\r\n",
        instance->generic.protocol_name,
        (unsigned long long)instance->generic.data,
        (unsigned long)instance->generic.serial,
        (unsigned long)instance->generic.cnt,
        (unsigned long)instance->generic.seed);
}

static const SubGhzDecodeEntry decode_volvo_s40_items[] = {
    {.name = SUBGHZ_PROTOCOL_VOLVO_S40_NAME, .get_string = volvo_s40_decode},
};
static const SubGhzDecodeRegistry decode_volvo_s40_registry = {
    .items = decode_volvo_s40_items,
    .size = COUNT_OF(decode_volvo_s40_items),
};
static const FlipperAppPluginDescriptor decode_volvo_s40_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_volvo_s40_registry};
const FlipperAppPluginDescriptor* decode_volvo_s40_ep(void) {
    return &decode_volvo_s40_descriptor;
}

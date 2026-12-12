/* decode_cardin_s466.fal : SD get_string for cardin_s466 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/cardin_s466.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* mirrors lib/subghz/protocols/cardin_s466.c's struct SubGhzProtocolDecoderCardinS466 layout */
typedef struct SubGhzProtocolDecoderCardinS466 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
} SubGhzProtocolDecoderCardinS466;

static void cardin_s466_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderCardinS466* instance = input->decoder;
    static const char* const rbutton[4] = {"11R", "10R", "01R", "00L?"};
    uint8_t btn = instance->generic.btn;
    furi_string_cat_printf(
        output,
        "%s 24bit\r\n"
        "Key:%06llX\r\n"
        "Sn:%05lX Btn:%s\r\n"
        "9 tri-state DIP switches, fixed code\r\n",
        instance->generic.protocol_name,
        (unsigned long long)instance->generic.data,
        (unsigned long)instance->generic.serial,
        rbutton[btn & 3u]);
}

static const SubGhzDecodeEntry decode_cardin_s466_items[] = {
    {.name = SUBGHZ_PROTOCOL_CARDIN_S466_NAME, .get_string = cardin_s466_decode},
};
static const SubGhzDecodeRegistry decode_cardin_s466_registry = {
    .items = decode_cardin_s466_items,
    .size = COUNT_OF(decode_cardin_s466_items),
};
static const FlipperAppPluginDescriptor decode_cardin_s466_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_cardin_s466_registry};
const FlipperAppPluginDescriptor* decode_cardin_s466_ep(void) {
    return &decode_cardin_s466_descriptor;
}

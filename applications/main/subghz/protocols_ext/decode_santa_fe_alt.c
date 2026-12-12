/* decode_santa_fe_alt.fal : SD get_string for santa_fe_alt (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/santa_fe_alt.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define SFE_ALT_BYTES 10u

/* mirrors lib/subghz/protocols/santa_fe_alt.c's struct layout */
struct SubGhzProtocolDecoderSantaFeAlt {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint8_t pkt[SFE_ALT_BYTES];
    bool valid;
};

static void santa_fe_alt_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderSantaFeAlt* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s\r\n"
        "(EXPERIMENTAL / unverified)\r\n"
        "Rolling:%08lX\r\n"
        "Serial:%06lX Cnt:%02lX\r\n"
        "Btn:%02X Checksum: %s\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.data,
        (unsigned long)instance->generic.serial,
        (unsigned long)instance->generic.cnt,
        instance->generic.btn,
        instance->valid ? "OK" : "FAIL");
}

static const SubGhzDecodeEntry decode_santa_fe_alt_items[] = {
    {.name = SUBGHZ_PROTOCOL_SANTA_FE_ALT_NAME, .get_string = santa_fe_alt_decode},
};
static const SubGhzDecodeRegistry decode_santa_fe_alt_registry = {
    .items = decode_santa_fe_alt_items,
    .size = COUNT_OF(decode_santa_fe_alt_items),
};
static const FlipperAppPluginDescriptor decode_santa_fe_alt_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_santa_fe_alt_registry};
const FlipperAppPluginDescriptor* decode_santa_fe_alt_ep(void) {
    return &decode_santa_fe_alt_descriptor;
}

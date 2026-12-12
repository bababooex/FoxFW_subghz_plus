/* decode_freezer.fal : SD get_string for freezer (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/freezer.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* mirrors lib/subghz/protocols/freezer.c's struct SubGhzProtocolDecoderFreezer layout */
typedef struct SubGhzProtocolDecoderFreezer {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint64_t last_data;
} SubGhzProtocolDecoderFreezer;

static void freezer_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->generic) return;
    const SubGhzBlockGeneric* generic = input->generic;
    furi_string_cat_printf(
        output,
        "%s 24bit\r\n"
        "Key:%06llX\r\n"
        "Sn:%05lX Btn:%01X\r\n"
        "Fixed code - no counter\r\n",
        generic->protocol_name,
        (unsigned long long)generic->data,
        (unsigned long)generic->serial,
        generic->btn);
}

static const SubGhzDecodeEntry decode_freezer_items[] = {
    {.name = SUBGHZ_PROTOCOL_FREEZER_NAME, .get_string = freezer_decode},
};
static const SubGhzDecodeRegistry decode_freezer_registry = {
    .items = decode_freezer_items,
    .size = COUNT_OF(decode_freezer_items),
};
static const FlipperAppPluginDescriptor decode_freezer_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_freezer_registry};
const FlipperAppPluginDescriptor* decode_freezer_ep(void) {
    return &decode_freezer_descriptor;
}

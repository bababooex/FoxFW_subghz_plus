/* decode_cardin_s508.fal : SD get_string for cardin_s508 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <string.h>

#include <lib/subghz/protocols/cardin_s508.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/toolbox/manchester_decoder.h>

/* mirrors lib/subghz/protocols/cardin_s508.c's struct SubGhzProtocolDecoderCardinS508 layout */
typedef struct SubGhzProtocolDecoderCardinS508 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    ManchesterState manchester_saved_state;
    uint16_t sync_shift;
    uint16_t payload_count;
    uint64_t payload_hi;
    uint64_t payload_lo;
    bool sync_locked;
    bool inverted;
    uint64_t last_hi;
    uint64_t last_lo;
    bool have_last;
} SubGhzProtocolDecoderCardinS508;

static void cardin_s508_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderCardinS508* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s\r\n"
        "Rolling (AES-128)\r\n"
        "Sync:110011110100\r\n"
        "Key:%08lX%08lX%08lX%08lX\r\n",
        instance->generic.protocol_name,
        (uint32_t)(instance->generic.data_2 >> 32),
        (uint32_t)(instance->generic.data_2 & 0xFFFFFFFF),
        (uint32_t)(instance->generic.data >> 32),
        (uint32_t)(instance->generic.data & 0xFFFFFFFF));
}

static const SubGhzDecodeEntry decode_cardin_s508_items[] = {
    {.name = SUBGHZ_PROTOCOL_CARDIN_S508_NAME, .get_string = cardin_s508_decode},
};
static const SubGhzDecodeRegistry decode_cardin_s508_registry = {
    .items = decode_cardin_s508_items,
    .size = COUNT_OF(decode_cardin_s508_items),
};
static const FlipperAppPluginDescriptor decode_cardin_s508_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_cardin_s508_registry};
const FlipperAppPluginDescriptor* decode_cardin_s508_ep(void) {
    return &decode_cardin_s508_descriptor;
}

/* decode_faac_tm.fal : SD get_string for faac_tm (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/faac_tm.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* mirrors lib/subghz/protocols/faac_tm.c's struct SubGhzProtocolDecoderFaacTm layout */
typedef struct SubGhzProtocolDecoderFaacTm {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint32_t te_sum;
    uint32_t measured_te;
} SubGhzProtocolDecoderFaacTm;

static void faac_tm_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderFaacTm* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 12bit\r\n"
        "Key:%03llX Te:%luus\r\n"
        "DIP-switch fixed code\r\n",
        instance->generic.protocol_name,
        (unsigned long long)instance->generic.data,
        (unsigned long)instance->measured_te);
}

static const SubGhzDecodeEntry decode_faac_tm_items[] = {
    {.name = SUBGHZ_PROTOCOL_FAAC_TM_NAME, .get_string = faac_tm_decode},
};
static const SubGhzDecodeRegistry decode_faac_tm_registry = {
    .items = decode_faac_tm_items,
    .size = COUNT_OF(decode_faac_tm_items),
};
static const FlipperAppPluginDescriptor decode_faac_tm_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_faac_tm_registry};
const FlipperAppPluginDescriptor* decode_faac_tm_ep(void) {
    return &decode_faac_tm_descriptor;
}

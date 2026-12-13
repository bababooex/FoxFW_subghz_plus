/* decode_bmw_fzv.fal : SD get_string for bmw_fzv (2026-12-13). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/bmw_fzv.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* mirrors lib/subghz/protocols/bmw_fzv.c's struct SubGhzProtocolDecoderBmwFzv prefix (base,
 * decoder, generic) - the fields after it are private to the resident decoder and unused here. */
typedef struct SubGhzProtocolDecoderBmwFzv {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
} SubGhzProtocolDecoderBmwFzv;

static void bmw_fzv_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderBmwFzv* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 64bit\r\n"
        "Id:%02lX\r\n"
        "Code:%016llX\r\n"
        "Rolling - cipher unknown\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        (unsigned long long)instance->generic.data);
}

static const SubGhzDecodeEntry decode_bmw_fzv_items[] = {
    {.name = SUBGHZ_PROTOCOL_BMW_FZV_NAME, .get_string = bmw_fzv_decode},
};
static const SubGhzDecodeRegistry decode_bmw_fzv_registry = {
    .items = decode_bmw_fzv_items,
    .size = COUNT_OF(decode_bmw_fzv_items),
};
static const FlipperAppPluginDescriptor decode_bmw_fzv_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_bmw_fzv_registry};
const FlipperAppPluginDescriptor* decode_bmw_fzv_ep(void) {
    return &decode_bmw_fzv_descriptor;
}

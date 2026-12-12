/* decode_kia_mobis.fal : SD get_string for kia_mobis (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/kia_mobis.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/toolbox/manchester_decoder.h>

#define KIA_MOBIS_FRAME_BYTES 9u

/* mirrors lib/subghz/protocols/kia_mobis.c's struct SubGhzProtocolDecoderKiaMobis layout */
typedef struct SubGhzProtocolDecoderKiaMobis {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    ManchesterState manchester_state;
    uint32_t window;
    uint32_t one_run;
    uint8_t frame[KIA_MOBIS_FRAME_BYTES];
    uint8_t count;
} SubGhzProtocolDecoderKiaMobis;

static void kia_mobis_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderKiaMobis* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 72bit\r\n"
        "Cnt:%04lX Btn:%01X\r\n"
        "Code:%016llX\r\n"
        "Rolling - cipher unknown\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.cnt,
        instance->generic.btn,
        (unsigned long long)instance->generic.data);
}

static const SubGhzDecodeEntry decode_kia_mobis_items[] = {
    {.name = SUBGHZ_PROTOCOL_KIA_MOBIS_NAME, .get_string = kia_mobis_decode},
};
static const SubGhzDecodeRegistry decode_kia_mobis_registry = {
    .items = decode_kia_mobis_items,
    .size = COUNT_OF(decode_kia_mobis_items),
};
static const FlipperAppPluginDescriptor decode_kia_mobis_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_kia_mobis_registry};
const FlipperAppPluginDescriptor* decode_kia_mobis_ep(void) {
    return &decode_kia_mobis_descriptor;
}

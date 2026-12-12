/* decode_kia_denso.fal : SD get_string for kia_denso (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/kia_denso.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/toolbox/manchester_decoder.h>

/* mirrors lib/subghz/protocols/kia_denso.c's struct SubGhzProtocolDecoderKiaDenso layout */
typedef struct SubGhzProtocolDecoderKiaDenso {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    ManchesterState manchester_state;
    uint32_t lead_window;
    uint64_t extra48;
    uint64_t code64;
    uint8_t count;
    bool have_last;
    uint64_t last_extra48;
    uint64_t last_code64;
} SubGhzProtocolDecoderKiaDenso;

static void kia_denso_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderKiaDenso* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 112bit\r\n"
        "Fob:%07lX\r\n"
        "Code:%016llX\r\n"
        "Rolling - cipher unknown\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        (unsigned long long)instance->generic.data);
}

static const SubGhzDecodeEntry decode_kia_denso_items[] = {
    {.name = SUBGHZ_PROTOCOL_KIA_DENSO_NAME, .get_string = kia_denso_decode},
};
static const SubGhzDecodeRegistry decode_kia_denso_registry = {
    .items = decode_kia_denso_items,
    .size = COUNT_OF(decode_kia_denso_items),
};
static const FlipperAppPluginDescriptor decode_kia_denso_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_kia_denso_registry};
const FlipperAppPluginDescriptor* decode_kia_denso_ep(void) {
    return &decode_kia_denso_descriptor;
}

/* decode_kia_forte.fal : SD get_string for kia_forte (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/kia_forte.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/toolbox/manchester_decoder.h>

#define KIA_FORTE_BYTES 11u

/* mirrors lib/subghz/protocols/kia_forte.c's struct SubGhzProtocolDecoderKiaForte layout */
typedef struct SubGhzProtocolDecoderKiaForte {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    ManchesterState manchester_state;
    uint8_t window;
    uint8_t frame[KIA_FORTE_BYTES];
    uint8_t count;
    uint64_t clock_us;
    bool have_last;
    uint8_t last_frame[KIA_FORTE_BYTES];
    uint64_t last_clock_us;
} SubGhzProtocolDecoderKiaForte;

static void kia_forte_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderKiaForte* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 88bit\r\n"
        "Fob:%06lX Btn:%02X\r\n"
        "Code:%016llX\r\n"
        "Rolling - cipher unknown\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        instance->generic.btn,
        (unsigned long long)instance->generic.data);
}

static const SubGhzDecodeEntry decode_kia_forte_items[] = {
    {.name = SUBGHZ_PROTOCOL_KIA_FORTE_NAME, .get_string = kia_forte_decode},
};
static const SubGhzDecodeRegistry decode_kia_forte_registry = {
    .items = decode_kia_forte_items,
    .size = COUNT_OF(decode_kia_forte_items),
};
static const FlipperAppPluginDescriptor decode_kia_forte_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_kia_forte_registry};
const FlipperAppPluginDescriptor* decode_kia_forte_ep(void) {
    return &decode_kia_forte_descriptor;
}

/* decode_lexus_ux.fal : SD get_string for lexus_ux (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/lexus_ux.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/toolbox/manchester_decoder.h>

#define LEXUS_UX_FRAME_BYTES 32u

/* mirrors lib/subghz/protocols/lexus_ux.c's struct SubGhzProtocolDecoderLexusUx layout */
typedef struct SubGhzProtocolDecoderLexusUx {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    ManchesterState manchester_state;
    bool have_prev_manchester;
    bool prev_manchester_bit;
    uint64_t window;
    uint8_t frame[LEXUS_UX_FRAME_BYTES];
    uint16_t count;
} SubGhzProtocolDecoderLexusUx;

static const char* const lexus_ux_names[2] = {"Lock", "Unlock"};

static void lexus_ux_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderLexusUx* instance = input->decoder;
    uint8_t btn = instance->generic.btn;
    const char* name = (btn == 0x2) ? lexus_ux_names[0] : (btn == 0x4) ? lexus_ux_names[1] : "?";
    furi_string_cat_printf(
        output,
        "%s 256bit\r\n"
        "Id:%08lX Btn:%01X %s\r\n"
        "Code(hi64):%016llX\r\n"
        "Rolling - cipher unknown\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        btn,
        name,
        (unsigned long long)instance->generic.data);
}

static const SubGhzDecodeEntry decode_lexus_ux_items[] = {
    {.name = SUBGHZ_PROTOCOL_LEXUS_UX_NAME, .get_string = lexus_ux_decode},
};
static const SubGhzDecodeRegistry decode_lexus_ux_registry = {
    .items = decode_lexus_ux_items,
    .size = COUNT_OF(decode_lexus_ux_items),
};
static const FlipperAppPluginDescriptor decode_lexus_ux_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_lexus_ux_registry};
const FlipperAppPluginDescriptor* decode_lexus_ux_ep(void) {
    return &decode_lexus_ux_descriptor;
}

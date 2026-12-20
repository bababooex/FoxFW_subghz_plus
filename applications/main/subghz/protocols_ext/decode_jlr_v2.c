/* decode_jlr_v2.fal : SD get_string for jlr_v2 (uses the generic block only - jlr_v2.c already
 * fills serial/btn/cnt, no private fields needed). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/jlr_v2.h>
#include <lib/subghz/blocks/generic.h>

static const char* jlr_v2_button_name(uint8_t btn) {
    switch(btn) {
    case 0x01: return "Lock";
    case 0x02: return "Unlock";
    case 0x04: return "Trunk";
    case 0x00: return "Release";
    default: return "?";
    }
}

static void jlr_v2_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->generic) return;
    const SubGhzBlockGeneric* generic = input->generic;
    furi_string_cat_printf(
        output,
        "%s %dbit\r\n"
        "ID:%08lX Btn:%02X %s\r\n"
        "Cnt:%04lX\r\n"
        "Cleartext rolling - no cipher\r\n",
        generic->protocol_name,
        generic->data_count_bit,
        (unsigned long)generic->serial,
        generic->btn,
        jlr_v2_button_name(generic->btn),
        (unsigned long)generic->cnt);
}

static const SubGhzDecodeEntry decode_jlr_v2_items[] = {
    {.name = SUBGHZ_PROTOCOL_JLR_V2_NAME, .get_string = jlr_v2_decode},
};
static const SubGhzDecodeRegistry decode_jlr_v2_registry = {
    .items = decode_jlr_v2_items,
    .size = COUNT_OF(decode_jlr_v2_items),
};
static const FlipperAppPluginDescriptor decode_jlr_v2_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_jlr_v2_registry};
const FlipperAppPluginDescriptor* decode_jlr_v2_ep(void) {
    return &decode_jlr_v2_descriptor;
}

/* decode_proteco.fal : SD get_string for proteco (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/proteco.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

static void proteco_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->generic) return;
    const SubGhzBlockGeneric* generic = input->generic;
    furi_string_cat_printf(
        output,
        "%s 24bit\r\n"
        "Key:%06llX\r\n"
        "Sn:%06lX Btn:%01X\r\n"
        "Fixed code - no counter\r\n",
        generic->protocol_name,
        (unsigned long long)generic->data,
        (unsigned long)generic->serial,
        generic->btn);
}

static const SubGhzDecodeEntry decode_proteco_items[] = {
    {.name = SUBGHZ_PROTOCOL_PROTECO_NAME, .get_string = proteco_decode},
};
static const SubGhzDecodeRegistry decode_proteco_registry = {
    .items = decode_proteco_items,
    .size = COUNT_OF(decode_proteco_items),
};
static const FlipperAppPluginDescriptor decode_proteco_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_proteco_registry};
const FlipperAppPluginDescriptor* decode_proteco_ep(void) {
    return &decode_proteco_descriptor;
}

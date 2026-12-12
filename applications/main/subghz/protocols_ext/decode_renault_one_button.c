/* decode_renault_one_button.fal : SD get_string for renault_one_button (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/renault_one_button.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define RENAULT_ONE_BUTTON_HALVES_CAP 512u

/* mirrors lib/subghz/protocols/renault_one_button.c's struct layout */
struct SubGhzProtocolDecoderRenaultOneButton {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    bool halves[RENAULT_ONE_BUTTON_HALVES_CAP];
    uint16_t halves_count;
    bool have_before;
    bool before;
    int8_t bits_scratch[RENAULT_ONE_BUTTON_HALVES_CAP / 2u];
};

static void renault_one_button_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderRenaultOneButton* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 72bit\r\n"
        "Id:%06lX\r\n"
        "Key:%016llX Chk:%02lX\r\n"
        "Rolling - cipher unknown\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        (unsigned long long)instance->generic.data,
        (unsigned long)instance->generic.seed);
}

static const SubGhzDecodeEntry decode_renault_one_button_items[] = {
    {.name = SUBGHZ_PROTOCOL_RENAULT_ONE_BUTTON_NAME, .get_string = renault_one_button_decode},
};
static const SubGhzDecodeRegistry decode_renault_one_button_registry = {
    .items = decode_renault_one_button_items,
    .size = COUNT_OF(decode_renault_one_button_items),
};
static const FlipperAppPluginDescriptor decode_renault_one_button_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_renault_one_button_registry};
const FlipperAppPluginDescriptor* decode_renault_one_button_ep(void) {
    return &decode_renault_one_button_descriptor;
}

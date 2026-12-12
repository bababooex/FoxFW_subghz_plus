/* decode_opel_rolling.fal : SD get_string for opel_rolling (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/opel_rolling.h>
#include <lib/subghz/blocks/generic.h>

#define OPEL_ROLLING_UNLOCK 0xAu
#define OPEL_ROLLING_LOCK 0xBu

static const char* const opel_rolling_names[2] = {"Unlock", "Lock"};

static void opel_rolling_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->generic) return;
    SubGhzBlockGeneric* generic = input->generic;
    uint8_t btn = generic->btn;
    const char* name = (btn == OPEL_ROLLING_UNLOCK) ? opel_rolling_names[0] :
                       (btn == OPEL_ROLLING_LOCK)   ? opel_rolling_names[1] :
                                                       "?";
    furi_string_cat_printf(
        output,
        "%s 60bit\r\n"
        "Key:%015llX\r\n"
        "Sn:%06lX Btn:%01X %s\r\n"
        "Cnt:%03lX\r\n",
        generic->protocol_name,
        (unsigned long long)generic->data,
        (unsigned long)generic->serial,
        btn,
        name,
        (unsigned long)generic->cnt);
}

static const SubGhzDecodeEntry decode_opel_rolling_items[] = {
    {.name = SUBGHZ_PROTOCOL_OPEL_ROLLING_NAME, .get_string = opel_rolling_decode},
};
static const SubGhzDecodeRegistry decode_opel_rolling_registry = {
    .items = decode_opel_rolling_items,
    .size = COUNT_OF(decode_opel_rolling_items),
};
static const FlipperAppPluginDescriptor decode_opel_rolling_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_opel_rolling_registry};
const FlipperAppPluginDescriptor* decode_opel_rolling_ep(void) {
    return &decode_opel_rolling_descriptor;
}

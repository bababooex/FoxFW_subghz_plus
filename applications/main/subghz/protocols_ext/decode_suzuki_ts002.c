/* decode_suzuki_ts002.fal : SD get_string for suzuki_ts002 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/suzuki_ts002.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* mirrors lib/subghz/protocols/suzuki_ts002.c's struct SubGhzProtocolDecoderSuzukiTs002 layout */
typedef struct SubGhzProtocolDecoderSuzukiTs002 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint32_t high;
    uint64_t hi64;
    uint8_t lo8;
    uint16_t count;
} SubGhzProtocolDecoderSuzukiTs002;

static const char* const suzuki_ts002_names[4] = {"Lock", "Unlock", "Lock (held)", "Unlock (held)"};

static void suzuki_ts002_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->generic) return;
    SubGhzBlockGeneric* generic = input->generic;

    uint8_t btn = generic->btn;
    const char* name = (btn == 0x01)   ? suzuki_ts002_names[0] :
                       (btn == 0x02)   ? suzuki_ts002_names[1] :
                       (btn == 0x21)   ? suzuki_ts002_names[2] :
                       (btn == 0x22)   ? suzuki_ts002_names[3] :
                                         "?";
    furi_string_cat_printf(
        output,
        "%s 72bit\r\n"
        "Sn:%06lX Btn:%02X %s\r\n"
        "Cnt:%03lX\r\n"
        "Fixed bits: %s\r\n",
        generic->protocol_name,
        (unsigned long)generic->serial,
        btn,
        name,
        (unsigned long)generic->cnt,
        generic->extra_check ? "match recorded remote" : "DIFFER (unverified)");
}

static const SubGhzDecodeEntry decode_suzuki_ts002_items[] = {
    {.name = SUBGHZ_PROTOCOL_SUZUKI_TS002_NAME, .get_string = suzuki_ts002_decode},
};
static const SubGhzDecodeRegistry decode_suzuki_ts002_registry = {
    .items = decode_suzuki_ts002_items,
    .size = COUNT_OF(decode_suzuki_ts002_items),
};
static const FlipperAppPluginDescriptor decode_suzuki_ts002_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_suzuki_ts002_registry};
const FlipperAppPluginDescriptor* decode_suzuki_ts002_ep(void) {
    return &decode_suzuki_ts002_descriptor;
}

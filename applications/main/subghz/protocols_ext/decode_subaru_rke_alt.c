/* decode_subaru_rke_alt.fal : SD get_string for subaru_rke_alt (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/subaru_rke_alt.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define SUBARU_ALT_BTN_LOCK   0x1u
#define SUBARU_ALT_BTN_UNLOCK 0x2u
#define SUBARU_ALT_BTN_TRUNK  0x4u
#define SUBARU_ALT_BTN_PANIC  0x8u

/* mirrors lib/subghz/protocols/subaru_rke_alt.c's struct layout */
struct SubGhzProtocolDecoderSubaruRkeAlt {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint64_t data;
    uint8_t bit_count;
    uint8_t pending_bit;
    bool valid;
};

static void subaru_rke_alt_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderSubaruRkeAlt* instance = input->decoder;

    FuriString* btn_str = furi_string_alloc();
    uint8_t btn = instance->generic.btn;
    furi_string_cat_str(btn_str, "[");
    if(btn & SUBARU_ALT_BTN_LOCK) furi_string_cat_str(btn_str, "Lock ");
    if(btn & SUBARU_ALT_BTN_UNLOCK) furi_string_cat_str(btn_str, "Unlock ");
    if(btn & SUBARU_ALT_BTN_TRUNK) furi_string_cat_str(btn_str, "Trunk ");
    if(btn & SUBARU_ALT_BTN_PANIC) furi_string_cat_str(btn_str, "Panic ");
    furi_string_cat_str(btn_str, "]");

    furi_string_cat_printf(
        output,
        "%s\r\n"
        "(EXPERIMENTAL / unverified)\r\n"
        "Id:%08lX Cnt:%02lX\r\n"
        "Btn:%01X %s\r\n"
        "Checksum: %s\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        (unsigned long)instance->generic.cnt,
        instance->generic.btn,
        furi_string_get_cstr(btn_str),
        instance->valid ? "OK" : "FAIL");

    furi_string_free(btn_str);
}

static const SubGhzDecodeEntry decode_subaru_rke_alt_items[] = {
    {.name = SUBGHZ_PROTOCOL_SUBARU_RKE_ALT_NAME, .get_string = subaru_rke_alt_decode},
};
static const SubGhzDecodeRegistry decode_subaru_rke_alt_registry = {
    .items = decode_subaru_rke_alt_items,
    .size = COUNT_OF(decode_subaru_rke_alt_items),
};
static const FlipperAppPluginDescriptor decode_subaru_rke_alt_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_subaru_rke_alt_registry};
const FlipperAppPluginDescriptor* decode_subaru_rke_alt_ep(void) {
    return &decode_subaru_rke_alt_descriptor;
}

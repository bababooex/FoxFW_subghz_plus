/* decode_vag_v1.fal : SD get_string for vag_v1 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"
#include <lib/subghz/protocols/vag_v1.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define VAG_V1_BTN_UNLOCK 1u
#define VAG_V1_BTN_LOCK   2u

/* Mirrors lib/subghz/protocols/vag_v1.c's struct exactly (same field order/size) -
 * this plugin reads the real decoder instance through this locally-duplicated layout. */
typedef struct SubGhzProtocolDecoderVagV1 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint64_t frame;
    uint8_t count;
} SubGhzProtocolDecoderVagV1;

static void vag_v1_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderVagV1* instance = input->decoder;

    const char* btn_name = (instance->generic.btn == VAG_V1_BTN_LOCK)   ? "Lock" :
                            (instance->generic.btn == VAG_V1_BTN_UNLOCK) ? "Unlock" :
                                                                            "?";
    /* "Sn:"/"Cnt:" (not "Uid:"/"State(LFSR):") on purpose: transmitter.c's compact
     * on-screen row (txv_after) only picks up these exact tags. */
    furi_string_cat_printf(
        output,
        "%s 60bit\r\n"
        "Key:%014llX\r\n"
        "Sn:%08lX Btn:%02X %s\r\n"
        "Cnt:%06lX\r\n"
        "No secret key - public LFSR obfuscation\r\n"
        "(Garcia et al., USENIX'16)\r\n",
        instance->generic.protocol_name,
        (unsigned long long)instance->generic.data,
        (unsigned long)instance->generic.serial,
        instance->generic.btn,
        btn_name,
        (unsigned long)instance->generic.cnt);
}

static const SubGhzDecodeEntry vag_v1_items[] = {
    {.name = SUBGHZ_PROTOCOL_VAG_V1_NAME, .get_string = vag_v1_decode}};
static const SubGhzDecodeRegistry vag_v1_registry = {.items = vag_v1_items, .size = 1};
static const FlipperAppPluginDescriptor decode_vag_v1_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &vag_v1_registry};
const FlipperAppPluginDescriptor* decode_vag_v1_ep(void) {
    return &decode_vag_v1_descriptor;
}

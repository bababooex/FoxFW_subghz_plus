/* decode_psa_two_button.fal : SD get_string for psa_two_button (externalized 2026-12-12; cipher
 * decode added 2026-12-13). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/psa_two_button.h>
#include <lib/subghz/protocols/psa_two_button_cipher.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/toolbox/manchester_decoder.h>

#define PSA_TWO_BUTTON_BYTES 10u

/* mirrors lib/subghz/protocols/psa_two_button.c's struct SubGhzProtocolDecoderPsaTwoButton layout */
typedef struct SubGhzProtocolDecoderPsaTwoButton {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    ManchesterState manchester_state;
    uint8_t frame[PSA_TWO_BUTTON_BYTES];
    uint8_t count;
} SubGhzProtocolDecoderPsaTwoButton;

static const char* const psa_two_button_names[2] = {"Unlock", "Lock"};

static void psa_two_button_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderPsaTwoButton* instance = input->decoder;
    uint8_t btn = instance->generic.btn;
    const char* name = (btn == 0xC) ? psa_two_button_names[0] :
                       (btn == 0x3) ? psa_two_button_names[1] :
                                      "?";
    uint16_t counter = 0;
    bool crc_valid = psa_two_button_cipher_decode(instance->generic.data, &counter);

    furi_string_cat_printf(
        output,
        "%s 76bit\r\n"
        "Sn:%02X Btn:%01X %s\r\n"
        "Code:%016llX\r\n",
        instance->generic.protocol_name,
        (unsigned int)instance->generic.serial,
        btn,
        name,
        (unsigned long long)instance->generic.data);

    if(crc_valid) {
        furi_string_cat_printf(output, "Cnt:%04X [OK]\r\n", counter);
    } else {
        furi_string_cat_printf(output, "Cnt:? [replay]\r\n");
    }
}

static const SubGhzDecodeEntry decode_psa_two_button_items[] = {
    {.name = SUBGHZ_PROTOCOL_PSA_TWO_BUTTON_NAME, .get_string = psa_two_button_decode},
};
static const SubGhzDecodeRegistry decode_psa_two_button_registry = {
    .items = decode_psa_two_button_items,
    .size = COUNT_OF(decode_psa_two_button_items),
};
static const FlipperAppPluginDescriptor decode_psa_two_button_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_psa_two_button_registry};
const FlipperAppPluginDescriptor* decode_psa_two_button_ep(void) {
    return &decode_psa_two_button_descriptor;
}

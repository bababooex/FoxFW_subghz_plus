/* decode_belkorn.fal : SD get_string for belkorn (ported from Doctor firmware, 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/belkorn.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/math.h>

/* mirrors lib/subghz/protocols/belkorn.c's struct SubGhzProtocolDecoderBelKorn layout */
typedef struct SubGhzProtocolDecoderBelKorn {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
} SubGhzProtocolDecoderBelKorn;

typedef struct {
    uint8_t serial_hi;
    uint32_t l24;
    uint8_t b3;
} BelKornOrigin;

#define BELKORN_L24_MASK   0xFFFFFFUL
#define BELKORN_STEP_A     0x810UL
#define BELKORN_STEP_B     0x1028UL
#define BELKORN_WRAP_A     0x1C282CUL
#define BELKORN_WRAP_B     0x80800UL
#define BELKORN_B3_STEP_A  0x10
#define BELKORN_B34_WRAP_B 0x108
#define BELKORN_B6_BIAS    0xBA
#define BELKORN_B4_BASE    0x5A
#define BELKORN_L24_AB     0x0748CCUL
#define BELKORN_B3_AB      0x30

static uint32_t belkorn_get(uint64_t data, uint64_t data_2, uint8_t pos, uint8_t len) {
    const uint64_t mask = ((uint64_t)1 << len) - 1;
    return (pos + len <= 64) ? (uint32_t)((data >> (64 - pos - len)) & mask) :
                               (uint32_t)((data_2 >> (118 - pos - len)) & mask);
}

static uint16_t belkorn_b6_wraps(uint16_t n) {
    return (n >> 8) + (((n & 0xFF) > 0x45) ? 1 : 0);
}

static uint32_t belkorn_jitter(uint8_t lap, uint8_t c) {
    const uint16_t v = (uint16_t)((c >> 1) - 3);
    uint32_t jitter = (uint32_t)lap << 21;
    for(uint8_t i = 0; i < 8; i++) {
        if(!((lap >> i) & 1)) {
            continue;
        }
        if(!((v >> (i + 1)) & 1)) {
            jitter += 257UL << (5 + i);
        }
        if(i && !((v >> (i - 1)) & 1)) {
            jitter += 1UL << (3 + i);
        }
    }
    return jitter;
}

static void belkorn_check_remote_controller(SubGhzBlockGeneric* instance, BelKornOrigin* origin) {
    const uint64_t data = instance->data;
    const uint64_t data_2 = instance->data_2;

    origin->serial_hi = belkorn_get(data, data_2, 12, 4);
    instance->serial = belkorn_get(data, data_2, 16, 32);
    instance->btn = belkorn_get(data, data_2, 112, 6);

    const uint32_t l24 = belkorn_get(data, data_2, 48, 8) |
                         (belkorn_get(data, data_2, 56, 8) << 8) |
                         (belkorn_get(data, data_2, 64, 8) << 16);
    const uint8_t b3 = belkorn_get(data, data_2, 72, 8);
    const uint8_t b4 = belkorn_get(data, data_2, 80, 8);
    const uint8_t b5 = belkorn_get(data, data_2, 88, 8);
    const uint8_t b6 = belkorn_get(data, data_2, 96, 8);
    const uint8_t c = belkorn_get(data, data_2, 104, 8);

    const uint16_t n = (uint16_t)(((uint16_t)((c & 1) ? b5 : b6) << 8) | c);
    instance->cnt = n;

    if(c & 1) {
        const uint16_t wraps = belkorn_b6_wraps(n);
        origin->l24 =
            (l24 - (uint32_t)(n >> 1) * BELKORN_STEP_B + (uint32_t)wraps * BELKORN_WRAP_B -
             belkorn_jitter(n >> 8, c) - BELKORN_L24_AB) &
            BELKORN_L24_MASK;
        origin->b3 = (uint8_t)((((uint16_t)b3 | (uint16_t)b4 << 8) - wraps * BELKORN_B34_WRAP_B) +
                               BELKORN_B3_AB);
    } else {
        origin->l24 =
            (l24 - (uint32_t)(n >> 1) * BELKORN_STEP_A - (uint32_t)(n >> 8) * BELKORN_WRAP_A) &
            BELKORN_L24_MASK;
        origin->b3 = (uint8_t)(b3 - (n >> 1) * BELKORN_B3_STEP_A);
    }
}

static void belkorn_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderBelKorn* instance = input->decoder;
    BelKornOrigin origin;
    belkorn_check_remote_controller(&instance->generic, &origin);

    furi_string_cat_printf(
        output,
        "%s %db\r\n"
        "Key:%lX%08lX\r\n"
        "Key2:%lX%08lX\r\n"
        "Sn:%01X%08lX Btn:%02X\r\n"
        "Cnt:%04lX",
        instance->generic.protocol_name,
        instance->generic.data_count_bit,
        (uint32_t)(instance->generic.data >> 32),
        (uint32_t)(instance->generic.data & 0xFFFFFFFF),
        (uint32_t)(instance->generic.data_2 >> 32),
        (uint32_t)(instance->generic.data_2 & 0xFFFFFFFF),
        origin.serial_hi,
        instance->generic.serial,
        instance->generic.btn,
        instance->generic.cnt);
}

static const SubGhzDecodeEntry decode_belkorn_items[] = {
    {.name = SUBGHZ_PROTOCOL_BELKORN_NAME, .get_string = belkorn_decode},
};
static const SubGhzDecodeRegistry decode_belkorn_registry = {
    .items = decode_belkorn_items,
    .size = COUNT_OF(decode_belkorn_items),
};
static const FlipperAppPluginDescriptor decode_belkorn_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_belkorn_registry};
const FlipperAppPluginDescriptor* decode_belkorn_ep(void) {
    return &decode_belkorn_descriptor;
}

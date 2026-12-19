/* decode_kia_v0.fal : SD get_string for kia_v0 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <string.h>

#include <lib/subghz/protocols/kia_v0.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/math.h>

#define KIA_V0_TYPE_KIA    1U
#define KIA_V0_TYPE_SUZUKI 2U
#define KIA_V0_TYPE_HONDA  3U
#define KIA_V0_TYPE_MITSU  4U

#define KIA_V0_BIT_COUNT_KIA    61U
#define KIA_V0_BIT_COUNT_SUZUKI 64U
#define KIA_V0_BIT_COUNT_HONDA  72U

typedef enum {
    KiaV0DecoderStepReset = 0,
    KiaV0DecoderStepPreamble,
    KiaV0DecoderStepSaveDuration,
    KiaV0DecoderStepCheckDuration,
} KiaV0DecoderStep;

/* mirrors lib/subghz/protocols/kia_v0.c's struct SubGhzProtocolDecoderKIA layout */
typedef struct SubGhzProtocolDecoderKIA {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint16_t preamble_pairs;
    uint16_t packet_bit_count;
    uint8_t type;
    uint64_t last_kia_data;
    bool have_last_kia;
} SubGhzProtocolDecoderKIA;

typedef struct {
    uint32_t serial;
    uint16_t counter;
    uint8_t button;
    uint8_t crc;
    uint8_t type;
    bool crc_valid;
} KiaV0Fields;

static const uint8_t kia_v0_honda_crc_table[16] = {
    0x4A,
    0x25,
    0x96,
    0x4B,
    0xA1,
    0xD4,
    0x6A,
    0x35,
    0x9E,
    0x4F,
    0xA3,
    0xD5,
    0xEE,
    0x77,
    0xBF,
    0xDB,
};

static const char* const kia_v0_honda_button_names[7] = {
    "Unlock",
    "Trunk",
    "Lock2",
    "Unlock2",
    "Trunk2",
    "Unlock3",
    "Trunk3",
};

#define kia_v0_crc8_poly(data, len) subghz_protocol_blocks_crc8((data), (len), 0x7F, 0x00)

static uint8_t kia_v0_reverse_bits8(uint8_t v) {
    v = (uint8_t)(((v & 0xF0U) >> 4U) | ((v & 0x0FU) << 4U));
    v = (uint8_t)(((v & 0xCCU) >> 2U) | ((v & 0x33U) << 2U));
    v = (uint8_t)(((v & 0xAAU) >> 1U) | ((v & 0x55U) << 1U));
    return v;
}

static void kia_v0_u64_to_bytes_be(uint64_t data, uint8_t bytes[8]) {
    for(size_t i = 0; i < 8U; i++) {
        bytes[i] = (uint8_t)(data >> ((7U - i) * 8U));
    }
}

static bool kia_v0_suzuki_verify_shifted_crc_words(uint32_t lo, uint32_t hi) {
    uint32_t r3 = ((lo >> 16) | (hi << 16)) & (uint32_t)~0xF0000000u;
    uint32_t r2 = (lo >> 12) & 0x0FU;
    uint32_t r1 = (hi >> 12) & 0xFFFFU;
    const uint8_t r4 = (uint8_t)((lo >> 4) & 0xFFU);

    r1 = ((r1 & 0xFFU) << 8) | ((r1 >> 8) & 0xFFU);

    uint8_t buf[6];
    buf[0] = (uint8_t)(r1 & 0xFFu);
    buf[1] = (uint8_t)((r1 >> 8) & 0xFFu);
    buf[2] = (uint8_t)((r3 >> 20) & 0xFFu);
    buf[3] = (uint8_t)((r3 >> 12) & 0xFFu);
    buf[4] = (uint8_t)((r3 >> 4) & 0xFFu);
    buf[5] = (uint8_t)(((r3 << 4) | (r2 & 0x0FU)) & 0xFFU);

    return (kia_v0_crc8_poly(buf, 6) == r4);
}

static bool kia_v0_suzuki_shifted_crc_valid(uint64_t shifted_key) {
    const uint32_t lo = (uint32_t)(shifted_key & 0xFFFFFFFFULL);
    const uint32_t hi = (uint32_t)((shifted_key >> 32) & 0xFFFFFFFFULL);
    return kia_v0_suzuki_verify_shifted_crc_words(lo, hi);
}

static uint8_t kia_v0_calculate_crc_poly(uint64_t data) {
    uint8_t crc_data[6];
    crc_data[0] = (data >> 48) & 0xFF;
    crc_data[1] = (data >> 40) & 0xFF;
    crc_data[2] = (data >> 32) & 0xFF;
    crc_data[3] = (data >> 24) & 0xFF;
    crc_data[4] = (data >> 16) & 0xFF;
    crc_data[5] = (data >> 8) & 0xFF;
    return kia_v0_crc8_poly(crc_data, 6);
}

static bool kia_v0_verify_crc_poly(uint64_t data) {
    uint8_t received_crc = data & 0xFF;
    return (kia_v0_calculate_crc_poly(data) == received_crc);
}

static uint8_t kia_v0_honda_fold_counter(uint16_t counter) {
    uint8_t value = 0;
    for(size_t index = 0; index < COUNT_OF(kia_v0_honda_crc_table); index++) {
        if((counter >> index) & 1U) {
            value ^= kia_v0_honda_crc_table[index];
        }
    }
    return value;
}

static uint8_t kia_v0_honda_crc(uint8_t header, uint16_t counter) {
    uint8_t value = kia_v0_honda_fold_counter(counter);
    switch(header) {
    case 0xAA:
        value ^= 0xA5;
        break;
    case 0x2A:
        value ^= 0x21;
        break;
    case 0x6A:
        value ^= 0x15;
        break;
    case 0xFA:
        value ^= 0x73;
        break;
    default:
        value ^= 0xC6;
        break;
    }
    return value;
}

static void kia_v0_parse_family_raw(uint64_t raw, uint8_t type, KiaV0Fields* fields) {
    fields->type = type;
    fields->serial = (type == KIA_V0_TYPE_SUZUKI) ? (uint32_t)((raw >> 16U) & 0x0FFFFFFFULL) :
                                                    (uint32_t)((raw >> 12U) & 0x0FFFFFFFULL);
    fields->button = (type == KIA_V0_TYPE_SUZUKI) ? (uint8_t)((raw >> 12U) & 0x0FU) :
                                                    (uint8_t)((raw >> 8U) & 0x0FU);
    fields->counter = (type == KIA_V0_TYPE_SUZUKI) ? (uint16_t)((raw >> 44U) & 0xFFFFU) :
                                                     (uint16_t)((raw >> 40U) & 0xFFFFU);
    fields->crc = (type == KIA_V0_TYPE_SUZUKI) ? (uint8_t)((raw >> 4U) & 0xFFU) :
                                                 (uint8_t)(raw & 0xFFU);
    fields->crc_valid = (type == KIA_V0_TYPE_SUZUKI) ? kia_v0_suzuki_shifted_crc_valid(raw) :
                                                       kia_v0_verify_crc_poly(raw);
}

static void kia_v0_parse_honda_key(uint64_t key, KiaV0Fields* fields) {
    uint8_t bytes[8];
    kia_v0_u64_to_bytes_be(key, bytes);
    fields->type = KIA_V0_TYPE_HONDA;
    fields->serial = ((uint32_t)bytes[3] << 16U) | ((uint32_t)bytes[4] << 8U) | (uint32_t)bytes[5];
    fields->counter = ((uint16_t)kia_v0_reverse_bits8(bytes[1]) << 8U) |
                      (uint16_t)kia_v0_reverse_bits8(bytes[2]);
    fields->button = bytes[6] >> 5U;
    fields->crc = bytes[7];
    fields->crc_valid = (kia_v0_honda_crc(bytes[6], fields->counter) == fields->crc);
}

static void kia_v0_parse_data(
    SubGhzBlockGeneric* generic,
    uint8_t type,
    KiaV0Fields* fields,
    uint16_t* packet_bit_count) {
    memset(fields, 0, sizeof(*fields));

    if(type == KIA_V0_TYPE_HONDA) {
        kia_v0_parse_honda_key(generic->data, fields);
        generic->data_count_bit = KIA_V0_BIT_COUNT_HONDA;
    } else {
        kia_v0_parse_family_raw(generic->data, type, fields);
        generic->data_count_bit = (type == KIA_V0_TYPE_SUZUKI) ? KIA_V0_BIT_COUNT_SUZUKI :
                                                                 KIA_V0_BIT_COUNT_KIA;
    }

    generic->serial = fields->serial;
    generic->cnt = fields->counter;
    generic->btn = fields->button;
    if(packet_bit_count) {
        *packet_bit_count = generic->data_count_bit;
    }
}

static const char* kia_v0_protocol_name(uint8_t type) {
    switch(type) {
    case KIA_V0_TYPE_SUZUKI:
        return "Suzuki V0";
    case KIA_V0_TYPE_HONDA:
        return "Honda V0";
    case KIA_V0_TYPE_MITSU:
        return "Mitsubishi V0";
    default:
        return SUBGHZ_PROTOCOL_KIA_V0_NAME;
    }
}

static const char* kia_v0_button_name(uint8_t button, uint8_t type) {
    if(type == KIA_V0_TYPE_HONDA) {
        if((button >= 1U) && (button <= COUNT_OF(kia_v0_honda_button_names))) {
            return kia_v0_honda_button_names[button - 1U];
        }
        return "??";
    }
    if(type == KIA_V0_TYPE_SUZUKI) {
        switch(button) {
        case 0x03:
            return "Lock";
        case 0x04:
            return "Unlock";
        case 0x02:
            return "Trunk";
        case 0x01:
            return "Panic";
        default:
            return "??";
        }
    }
    if(type == KIA_V0_TYPE_MITSU) {
        /* Same bit position/mask as the original mitsubishi_v0a.c (button = (data >>
         * 8) & 0xF), but a different name table than Kia's own 0x01..0x04 - button 0
         * ("Unknown") is a real, expected value here, not a parse failure, and 4 is
         * "Horn", not "Panic". Falling through to Kia's switch below showed "??"
         * for every Mitsubishi frame whose button was 0, and "Panic" for Horn (4). */
        switch(button) {
        case 0x01:
            return "Lock";
        case 0x02:
            return "Unlock";
        case 0x03:
            return "Trunk";
        case 0x04:
            return "Horn";
        default:
            return "Unknown";
        }
    }
    switch(button) {
    case 0x01:
        return "Lock";
    case 0x02:
        return "Unlock";
    case 0x03:
        return "Trunk";
    case 0x04:
        return "Panic";
    default:
        return "??";
    }
}

static void kia_v0_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderKIA* instance = input->decoder;
    KiaV0Fields fields;
    kia_v0_parse_data(&instance->generic, instance->type, &fields, &instance->packet_bit_count);

    uint8_t custom_btn_id = subghz_custom_btn_get();
    uint8_t display_btn = (custom_btn_id == SUBGHZ_CUSTOM_BTN_OK) ? fields.button : custom_btn_id;
    if(instance->type == KIA_V0_TYPE_SUZUKI) {
        switch(custom_btn_id) {
        case SUBGHZ_CUSTOM_BTN_UP:
            display_btn = 0x03U;
            break;
        case SUBGHZ_CUSTOM_BTN_DOWN:
            display_btn = 0x04U;
            break;
        case SUBGHZ_CUSTOM_BTN_LEFT:
            display_btn = 0x02U;
            break;
        case SUBGHZ_CUSTOM_BTN_RIGHT:
            display_btn = 0x01U;
            break;
        default:
            break;
        }
    } else if(instance->type == KIA_V0_TYPE_HONDA) {
        switch(custom_btn_id) {
        case SUBGHZ_CUSTOM_BTN_UP:
            display_btn = 0x03U;
            break;
        case SUBGHZ_CUSTOM_BTN_DOWN:
            display_btn = 0x01U;
            break;
        case SUBGHZ_CUSTOM_BTN_LEFT:
            display_btn = 0x02U;
            break;
        default:
            break;
        }
    }

    const char* sn_fmt =
        (instance->type == KIA_V0_TYPE_HONDA) ?
            "%s %ubit\r\nKey:%016llX\r\nSn:%06lX Btn:%01X [%s]\r\nCnt:%04X CRC:%02X [%s]\r\n" :
            "%s %ubit\r\nKey:%016llX\r\nSn:%07lX Btn:%01X [%s]\r\nCnt:%04X CRC:%02X [%s]\r\n";
    furi_string_cat_printf(
        output,
        sn_fmt,
        kia_v0_protocol_name(instance->type),
        instance->packet_bit_count,
        (unsigned long long)instance->generic.data,
        (unsigned long)fields.serial,
        display_btn,
        kia_v0_button_name(display_btn, instance->type),
        fields.counter,
        fields.crc,
        fields.crc_valid ? "OK" : "ERR");
}

static const SubGhzDecodeEntry decode_kia_v0_items[] = {
    {.name = SUBGHZ_PROTOCOL_KIA_V0_NAME, .get_string = kia_v0_decode},
};
static const SubGhzDecodeRegistry decode_kia_v0_registry = {
    .items = decode_kia_v0_items,
    .size = COUNT_OF(decode_kia_v0_items),
};
static const FlipperAppPluginDescriptor decode_kia_v0_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_kia_v0_registry};
const FlipperAppPluginDescriptor* decode_kia_v0_ep(void) {
    return &decode_kia_v0_descriptor;
}

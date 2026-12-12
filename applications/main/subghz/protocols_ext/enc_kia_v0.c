/* enc_kia_v0.fal : SD encoder for kia_v0 (externalized 2026-12-12). */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_kia_v0 enc_kia_v0__subghz_protocol_kia_v0
#define subghz_protocol_encoder_kia_alloc enc_kia_v0__subghz_protocol_encoder_kia_alloc
#define subghz_protocol_encoder_kia_deserialize enc_kia_v0__subghz_protocol_encoder_kia_deserialize
#define subghz_protocol_encoder_kia_free enc_kia_v0__subghz_protocol_encoder_kia_free
#define subghz_protocol_encoder_kia_stop enc_kia_v0__subghz_protocol_encoder_kia_stop
#define subghz_protocol_encoder_kia_yield enc_kia_v0__subghz_protocol_encoder_kia_yield
#define subghz_protocol_encoder_kia_set_button enc_kia_v0__subghz_protocol_encoder_kia_set_button
#define subghz_protocol_encoder_kia_set_counter enc_kia_v0__subghz_protocol_encoder_kia_set_counter
#define subghz_protocol_encoder_kia_increment_counter \
    enc_kia_v0__subghz_protocol_encoder_kia_increment_counter
#define subghz_protocol_encoder_kia_get_counter enc_kia_v0__subghz_protocol_encoder_kia_get_counter
#define subghz_protocol_encoder_kia_get_button enc_kia_v0__subghz_protocol_encoder_kia_get_button
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <string.h>
#include <lib/subghz/protocols/kia_v0.h>
#include <lib/subghz/blocks/const.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/math.h>

static const SubGhzBlockConst subghz_protocol_kia_const = {
    .te_short = 250,
    .te_long = 500,
    .te_delta = 100,
    .min_count_bit_for_found = 61,
};

#define KIA_V0_TYPE_KIA    1U
#define KIA_V0_TYPE_SUZUKI 2U
#define KIA_V0_TYPE_HONDA  3U
#define KIA_V0_TYPE_MITSU  4U

#define KIA_V0_BIT_COUNT_KIA    61U
#define KIA_V0_BIT_COUNT_SUZUKI 64U
#define KIA_V0_BIT_COUNT_HONDA  72U

#define KIA_V0_KIA_GAP      1000U
#define KIA_V0_SUZUKI_GAP      2000U

#define KIA_V0_TYPE1_SYNC                750U
#define KIA_V0_TYPE1_PREAMBLE_PAIRS      0x13FU
#define KIA_V0_TYPE2_PREAMBLE_PAIRS      0x140U
#define KIA_V0_TAIL_PREAMBLE_PAIRS       0x0FU
#define KIA_V0_MITSU_TAIL_PREAMBLE_PAIRS 0x50U
#define KIA_V0_HONDA_PREAMBLE_PAIRS      40U
#define KIA_V0_HONDA_SYNC_PAIRS          4U
#define KIA_V0_HONDA_WIRE_BITS           56U

#define KIA_V0_UPLOAD_CAPACITY                                                       \
    ((KIA_V0_TYPE2_PREAMBLE_PAIRS * 2U) + 2U + (KIA_V0_BIT_COUNT_SUZUKI * 2U) + 3U + \
     (KIA_V0_MITSU_TAIL_PREAMBLE_PAIRS * 2U) + (KIA_V0_BIT_COUNT_SUZUKI * 2U) + 4U)
#define KIA_V0_ENCODER_DEFAULT_REPEAT 3U

typedef struct {
    uint32_t serial;
    uint16_t counter;
    uint8_t button;
    uint8_t crc;
    uint8_t type;
    bool crc_valid;
} KiaV0Fields;

typedef struct SubGhzProtocolEncoderKIA {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;

    uint8_t type;
} SubGhzProtocolEncoderKIA;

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

static uint8_t kia_v0_suzuki_crc8_from_fields(uint32_t serial, uint8_t button, uint32_t counter) {
    uint8_t buf[6];
    const uint16_t cnt_u16 = (uint16_t)(counter & 0xFFFFU);
    const uint16_t c_sw = (uint16_t)((cnt_u16 << 8) | (cnt_u16 >> 8));
    buf[0] = (uint8_t)(c_sw & 0xFFU);
    buf[1] = (uint8_t)((c_sw >> 8) & 0xFFU);
    buf[2] = (uint8_t)((serial >> 20) & 0xFFU);
    buf[3] = (uint8_t)((serial >> 12) & 0xFFU);
    buf[4] = (uint8_t)((serial >> 4) & 0xFFU);
    buf[5] = (uint8_t)((button & 0xFFU) | ((uint8_t)((uint32_t)serial << 4)));
    return kia_v0_crc8_poly(buf, 6);
}

static uint64_t kia_v0_suzuki_shifted_key_from_fields(
    uint32_t serial,
    uint8_t button,
    uint32_t counter,
    uint8_t crc_byte) {
    const uint32_t r8 = ((uint32_t)serial << 16) | ((uint32_t)crc_byte << 4) |
                        (((uint32_t)button & 0x0FU) << 12);
    const uint32_t r5 =
        (uint32_t)(((serial >> 16) & 0xFFFU) | (((uint32_t)(counter & 0xFFFFU)) << 12)) |
        0xF0000000U;
    return ((uint64_t)r5 << 32) | (uint64_t)r8;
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

static uint64_t kia_v0_honda_transform(uint64_t data) {
    uint8_t bytes[8];
    kia_v0_u64_to_bytes_be(data, bytes);
    for(size_t index = 0; index < 8; index++) {
        bytes[index] = kia_v0_reverse_bits8(bytes[index]);
    }
    uint64_t out = 0;
    for(size_t i = 0; i < 8U; i++) {
        out = (out << 8U) | bytes[i];
    }
    return out;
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

static uint8_t kia_v0_honda_header(uint8_t button) {
    const uint8_t button_3bit = button & 0x07U;
    const uint8_t base = (button_3bit == 0x07U) ? 0x1AU : 0x0AU;
    return (uint8_t)(((button_3bit << 5U) & 0xE0U) | base);
}

static uint64_t
    kia_v0_build_kia_raw(uint32_t serial, uint8_t button, uint16_t counter, uint8_t crc) {
    const uint32_t high = 0x0F000000UL | (((uint32_t)counter & 0xFFFFUL) << 8U) |
                          ((serial >> 20U) & 0xFFUL);
    const uint32_t low = (((uint32_t)serial & 0x000FFFFFUL) << 12U) |
                         (((uint32_t)button & 0x0FUL) << 8U) | crc;
    return ((uint64_t)high << 32U) | low;
}

static uint64_t kia_v0_build_honda_key(uint32_t serial, uint8_t button, uint16_t counter) {
    const uint8_t header = kia_v0_honda_header(button);
    const uint8_t crc = kia_v0_honda_crc(header, counter);
    const uint8_t bytes[8] = {
        0xF0,
        kia_v0_reverse_bits8((uint8_t)(counter >> 8U)),
        kia_v0_reverse_bits8((uint8_t)counter),
        (uint8_t)(serial >> 16U),
        (uint8_t)(serial >> 8U),
        (uint8_t)serial,
        header,
        crc,
    };
    uint64_t data = 0;
    for(size_t i = 0; i < 8U; i++) {
        data = (data << 8U) | bytes[i];
    }
    return data;
}

static uint8_t kia_v0_infer_type_from_bits(uint32_t bits) {
    if(bits == KIA_V0_BIT_COUNT_KIA) return KIA_V0_TYPE_KIA;
    if(bits == KIA_V0_BIT_COUNT_SUZUKI) return KIA_V0_TYPE_SUZUKI;
    if(bits == KIA_V0_BIT_COUNT_HONDA) return KIA_V0_TYPE_HONDA;
    return KIA_V0_TYPE_KIA;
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

static uint8_t kia_v0_type_from_protocol_name(const char* name) {
    if(!name) return 0;
    if((strcmp(name, "Mitsu v0") == 0) || (strcmp(name, "Mitsu V0") == 0) ||
       (strcmp(name, "Mitsubishi v0") == 0) || (strcmp(name, "Mitsubishi V0") == 0)) {
        return KIA_V0_TYPE_MITSU;
    }
    if((strcmp(name, "Suzuki") == 0) || (strcmp(name, "Suzuki V0") == 0)) {
        return KIA_V0_TYPE_SUZUKI;
    }
    if((strcmp(name, "Honda v0") == 0) || (strcmp(name, "Honda V0") == 0)) {
        return KIA_V0_TYPE_HONDA;
    }
    return 0;
}

static uint64_t kia_v0_build_frame(uint8_t type, uint32_t serial, uint8_t button, uint16_t counter) {
    if(type == KIA_V0_TYPE_HONDA) {
        return kia_v0_build_honda_key(serial, button & 0x07U, counter);
    }
    if(type == KIA_V0_TYPE_SUZUKI) {
        const uint8_t crc = kia_v0_suzuki_crc8_from_fields(serial, button & 0x0FU, counter);
        return kia_v0_suzuki_shifted_key_from_fields(serial, button & 0x0FU, counter, crc);
    }
    const uint64_t partial = kia_v0_build_kia_raw(serial, button & 0x0FU, counter, 0);
    const uint8_t crc = kia_v0_calculate_crc_poly(partial);
    return kia_v0_build_kia_raw(serial, button & 0x0FU, counter, crc);
}

/* KAT's generic-button convention: for Kia/Mitsubishi the SUBGHZ_CUSTOM_BTN_UP/DOWN/LEFT/RIGHT
 * values (1/2/3/4) already equal that type's own Lock/Unlock/Trunk/Panic codes; Suzuki and Honda
 * use different native codes for the same four (three for Honda, which has no Panic) directions. */
static uint8_t kia_v0_map_button(uint8_t type, uint8_t custom_btn_id, uint8_t original_btn) {
    switch(type) {
    case KIA_V0_TYPE_SUZUKI:
        switch(custom_btn_id) {
        case SUBGHZ_CUSTOM_BTN_UP:
            return 0x03U;
        case SUBGHZ_CUSTOM_BTN_DOWN:
            return 0x04U;
        case SUBGHZ_CUSTOM_BTN_LEFT:
            return 0x02U;
        case SUBGHZ_CUSTOM_BTN_RIGHT:
            return 0x01U;
        default:
            return original_btn;
        }
    case KIA_V0_TYPE_HONDA:
        switch(custom_btn_id) {
        case SUBGHZ_CUSTOM_BTN_UP:
            return 0x03U;
        case SUBGHZ_CUSTOM_BTN_DOWN:
            return 0x01U;
        case SUBGHZ_CUSTOM_BTN_LEFT:
            return 0x02U;
        default:
            return original_btn;
        }
    default:
        switch(custom_btn_id) {
        case SUBGHZ_CUSTOM_BTN_UP:
            return 0x01U;
        case SUBGHZ_CUSTOM_BTN_DOWN:
            return 0x02U;
        case SUBGHZ_CUSTOM_BTN_LEFT:
            return 0x03U;
        case SUBGHZ_CUSTOM_BTN_RIGHT:
            return 0x04U;
        default:
            return original_btn;
        }
    }
}

static size_t kia_v0_append_short_pairs(LevelDuration* upload, size_t index, size_t count) {
    for(size_t i = 0; i < count && index + 2U <= KIA_V0_UPLOAD_CAPACITY; i++) {
        upload[index++] = level_duration_make(true, (uint32_t)subghz_protocol_kia_const.te_short);
        upload[index++] = level_duration_make(false, (uint32_t)subghz_protocol_kia_const.te_short);
    }
    return index;
}

static size_t
    kia_v0_append_data_pairs(LevelDuration* upload, size_t index, uint64_t data, uint8_t bit_count) {
    for(int bit = bit_count - 1; bit >= 0 && index + 2U <= KIA_V0_UPLOAD_CAPACITY; bit--) {
        const uint32_t duration = ((data >> bit) & 1ULL) ?
                                      (uint32_t)subghz_protocol_kia_const.te_long :
                                      (uint32_t)subghz_protocol_kia_const.te_short;
        upload[index++] = level_duration_make(true, duration);
        upload[index++] = level_duration_make(false, duration);
    }
    return index;
}

static void kia_v0_build_kia_upload(SubGhzProtocolEncoderKIA* instance, uint64_t raw) {
    size_t index = 0;
    LevelDuration* up = instance->encoder.upload;

    up[index++] = level_duration_make(true, KIA_V0_TYPE1_SYNC);
    up[index++] = level_duration_make(false, KIA_V0_TYPE1_SYNC);
    index = kia_v0_append_short_pairs(up, index, KIA_V0_TYPE1_PREAMBLE_PAIRS);
    index = kia_v0_append_data_pairs(up, index, raw, KIA_V0_BIT_COUNT_KIA);
    up[index++] = level_duration_make(true, 1500);
    up[index++] = level_duration_make(false, 1500);
    index = kia_v0_append_short_pairs(up, index, KIA_V0_TAIL_PREAMBLE_PAIRS);
    index = kia_v0_append_data_pairs(up, index, raw, KIA_V0_BIT_COUNT_KIA);
    up[index++] = level_duration_make(true, KIA_V0_KIA_GAP);

    instance->encoder.front = 0;
    instance->encoder.size_upload = index;
}

static void kia_v0_build_mitsu_upload(SubGhzProtocolEncoderKIA* instance, uint64_t raw) {
    size_t index = 0;
    LevelDuration* up = instance->encoder.upload;

    up[index++] = level_duration_make(true, KIA_V0_TYPE1_SYNC);
    up[index++] = level_duration_make(false, KIA_V0_TYPE1_SYNC);
    index = kia_v0_append_short_pairs(up, index, KIA_V0_TYPE1_PREAMBLE_PAIRS);
    index = kia_v0_append_data_pairs(up, index, raw, KIA_V0_BIT_COUNT_KIA);
    up[index++] = level_duration_make(true, 1500);
    up[index++] = level_duration_make(false, 1500);
    index = kia_v0_append_short_pairs(up, index, KIA_V0_MITSU_TAIL_PREAMBLE_PAIRS);
    index = kia_v0_append_data_pairs(up, index, raw, KIA_V0_BIT_COUNT_KIA);
    up[index++] = level_duration_make(true, 1500);
    up[index++] = level_duration_make(false, 1500);

    instance->encoder.front = 0;
    instance->encoder.size_upload = index;
}

static void kia_v0_build_suzuki_upload(SubGhzProtocolEncoderKIA* instance, uint64_t shifted) {
    size_t index = 0;
    LevelDuration* up = instance->encoder.upload;

    index = kia_v0_append_short_pairs(up, index, KIA_V0_TYPE2_PREAMBLE_PAIRS);
    index = kia_v0_append_data_pairs(up, index, shifted, KIA_V0_BIT_COUNT_SUZUKI);
    up[index++] = level_duration_make(false, KIA_V0_SUZUKI_GAP);
    up[index++] = level_duration_make(true, KIA_V0_SUZUKI_GAP);
    up[index++] = level_duration_make(false, (uint32_t)subghz_protocol_kia_const.te_short);
    index = kia_v0_append_short_pairs(up, index, KIA_V0_TAIL_PREAMBLE_PAIRS);
    index = kia_v0_append_data_pairs(up, index, shifted, KIA_V0_BIT_COUNT_SUZUKI);

    instance->encoder.front = 0;
    instance->encoder.size_upload = index;
}

static void kia_v0_build_honda_upload(SubGhzProtocolEncoderKIA* instance, uint64_t raw) {
    size_t index = 0;
    LevelDuration* up = instance->encoder.upload;
    const uint64_t transformed = kia_v0_honda_transform(raw);

    index = kia_v0_append_short_pairs(up, index, KIA_V0_HONDA_PREAMBLE_PAIRS);
    for(size_t pair = 0; pair < KIA_V0_HONDA_SYNC_PAIRS; pair++) {
        up[index++] = level_duration_make(true, (uint32_t)subghz_protocol_kia_const.te_long);
        up[index++] = level_duration_make(false, (uint32_t)subghz_protocol_kia_const.te_long);
    }
    index = kia_v0_append_data_pairs(up, index, transformed, KIA_V0_HONDA_WIRE_BITS);
    up[index++] = level_duration_make(true, KIA_V0_KIA_GAP);

    instance->encoder.front = 0;
    instance->encoder.size_upload = index;
}

static void kia_v0_build_upload_for_type(SubGhzProtocolEncoderKIA* instance) {
    switch(instance->type) {
    case KIA_V0_TYPE_SUZUKI:
        kia_v0_build_suzuki_upload(instance, instance->generic.data);
        break;
    case KIA_V0_TYPE_HONDA:
        kia_v0_build_honda_upload(instance, instance->generic.data);
        break;
    case KIA_V0_TYPE_MITSU:
        kia_v0_build_mitsu_upload(instance, instance->generic.data);
        break;
    default:
        kia_v0_build_kia_upload(instance, instance->generic.data);
        break;
    }
}

void* subghz_protocol_encoder_kia_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolEncoderKIA* instance = calloc(1, sizeof(SubGhzProtocolEncoderKIA));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_kia_v0;
    instance->generic.protocol_name = instance->base.protocol->name;
    instance->encoder.repeat = KIA_V0_ENCODER_DEFAULT_REPEAT;
    instance->encoder.upload = malloc(KIA_V0_UPLOAD_CAPACITY * sizeof(LevelDuration));
    furi_check(instance->encoder.upload);
    return instance;
}

void subghz_protocol_encoder_kia_free(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderKIA* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

void subghz_protocol_encoder_kia_stop(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderKIA* instance = context;
    instance->encoder.is_running = false;
}

LevelDuration subghz_protocol_encoder_kia_yield(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderKIA* instance = context;
    if(instance->encoder.repeat == 0 || !instance->encoder.is_running) {
        instance->encoder.is_running = false;
        return level_duration_reset();
    }
    LevelDuration ret = instance->encoder.upload[instance->encoder.front];
    if(++instance->encoder.front == instance->encoder.size_upload) {
        instance->encoder.repeat--;
        instance->encoder.front = 0;
    }
    return ret;
}

void subghz_protocol_encoder_kia_set_button(void* context, uint8_t button) {
    furi_check(context);
    SubGhzProtocolEncoderKIA* instance = context;
    instance->generic.btn = (instance->type == KIA_V0_TYPE_HONDA) ? (button & 0x07U) :
                                                                    (button & 0x0FU);
}

void subghz_protocol_encoder_kia_set_counter(void* context, uint16_t counter) {
    furi_check(context);
    SubGhzProtocolEncoderKIA* instance = context;
    instance->generic.cnt = counter;
}

void subghz_protocol_encoder_kia_increment_counter(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderKIA* instance = context;
    instance->generic.cnt = (instance->generic.cnt + 1U) & 0xFFFFU;
}

uint16_t subghz_protocol_encoder_kia_get_counter(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderKIA* instance = context;
    return (uint16_t)(instance->generic.cnt & 0xFFFFU);
}

uint8_t subghz_protocol_encoder_kia_get_button(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderKIA* instance = context;
    return (uint8_t)instance->generic.btn;
}

SubGhzProtocolStatus
    subghz_protocol_encoder_kia_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolEncoderKIA* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
    instance->encoder.repeat = KIA_V0_ENCODER_DEFAULT_REPEAT;

    SubGhzProtocolStatus status =
        subghz_block_generic_deserialize(&instance->generic, flipper_format);
    if(status != SubGhzProtocolStatusOk) return status;

    const uint32_t bits = instance->generic.data_count_bit;
    if(bits != KIA_V0_BIT_COUNT_KIA && bits != KIA_V0_BIT_COUNT_SUZUKI &&
       bits != KIA_V0_BIT_COUNT_HONDA) {
        return SubGhzProtocolStatusErrorValueBitCount;
    }

    uint32_t type_u32 = kia_v0_infer_type_from_bits(bits);
    flipper_format_rewind(flipper_format);
    if(flipper_format_read_uint32(flipper_format, "Type", &type_u32, 1) && type_u32 >= 1 &&
       type_u32 <= 4) {
        instance->type = (uint8_t)type_u32;
    } else {
        FuriString* proto = furi_string_alloc();
        uint8_t named = 0;
        flipper_format_rewind(flipper_format);
        if(flipper_format_read_string(flipper_format, "Protocol", proto)) {
            named = kia_v0_type_from_protocol_name(furi_string_get_cstr(proto));
        }
        furi_string_free(proto);
        instance->type = named ? named : (uint8_t)kia_v0_infer_type_from_bits(bits);
    }

    KiaV0Fields fields;
    kia_v0_parse_data(&instance->generic, instance->type, &fields, NULL);

    uint32_t ser_u32 = instance->generic.serial;
    uint32_t cnt_u32 = instance->generic.cnt;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Serial", &ser_u32, 1);
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Cnt", &cnt_u32, 1);

    /* Button remap: UP/DOWN/LEFT/RIGHT -> this type's native code; OK/no-override keeps the
     * captured button. */
    subghz_custom_btn_set_original_if_unset(fields.button);
    subghz_custom_btn_set_max(instance->type == KIA_V0_TYPE_HONDA ? 3U : 4U);
    uint8_t button =
        kia_v0_map_button(instance->type, subghz_custom_btn_get(), fields.button);
    subghz_block_generic_global_button_override_get(&button);

    uint32_t cnt_mult = furi_hal_subghz_get_rolling_counter_mult();
    if(cnt_mult == 0U) cnt_mult = 1U;
    uint32_t override_cnt = 0;
    if(subghz_block_generic_global_counter_override_get(&override_cnt)) {
        cnt_u32 = override_cnt;
    } else {
        cnt_u32 += cnt_mult;
    }

    instance->generic.serial = ser_u32;
    instance->generic.btn = button;
    instance->generic.cnt = cnt_u32 & 0xFFFFU;
    instance->generic.data = kia_v0_build_frame(
        instance->type, instance->generic.serial, button, (uint16_t)instance->generic.cnt);
    instance->generic.data_count_bit = (instance->type == KIA_V0_TYPE_SUZUKI) ?
                                            KIA_V0_BIT_COUNT_SUZUKI :
                                        (instance->type == KIA_V0_TYPE_HONDA) ?
                                            KIA_V0_BIT_COUNT_HONDA :
                                            KIA_V0_BIT_COUNT_KIA;

    uint32_t repeat = KIA_V0_ENCODER_DEFAULT_REPEAT;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Repeat", &repeat, 1);
    instance->encoder.repeat = repeat ? repeat : KIA_V0_ENCODER_DEFAULT_REPEAT;

    kia_v0_build_upload_for_type(instance);
    if(instance->encoder.size_upload == 0) {
        return SubGhzProtocolStatusErrorEncoderGetUpload;
    }

    uint8_t key_bytes[8];
    kia_v0_u64_to_bytes_be(instance->generic.data, key_bytes);
    flipper_format_rewind(flipper_format);
    flipper_format_insert_or_update_hex(flipper_format, "Key", key_bytes, sizeof(key_bytes));
    flipper_format_rewind(flipper_format);
    flipper_format_insert_or_update_uint32(flipper_format, "Serial", &instance->generic.serial, 1);
    flipper_format_rewind(flipper_format);
    uint32_t btn_store = instance->generic.btn;
    flipper_format_insert_or_update_uint32(flipper_format, "Btn", &btn_store, 1);
    flipper_format_rewind(flipper_format);
    flipper_format_insert_or_update_uint32(flipper_format, "Cnt", &instance->generic.cnt, 1);
    flipper_format_rewind(flipper_format);
    uint32_t type_store = instance->type;
    flipper_format_insert_or_update_uint32(flipper_format, "Type", &type_store, 1);

    instance->encoder.is_running = true;
    return SubGhzProtocolStatusOk;
}

static const SubGhzProtocolEncoder enc_kia_v0_vt = {
    .alloc = subghz_protocol_encoder_kia_alloc,
    .free = subghz_protocol_encoder_kia_free,
    .deserialize = subghz_protocol_encoder_kia_deserialize,
    .stop = subghz_protocol_encoder_kia_stop,
    .yield = subghz_protocol_encoder_kia_yield,
};

const SubGhzProtocol subghz_protocol_kia_v0 = {
    .name = SUBGHZ_PROTOCOL_KIA_V0_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_315 | SubGhzProtocolFlag_433 | SubGhzProtocolFlag_AM |
            SubGhzProtocolFlag_FM | SubGhzProtocolFlag_Decodable | SubGhzProtocolFlag_Load |
            SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = NULL,
    .encoder = &enc_kia_v0_vt,
};

static const SubGhzEncodePluginEntry enc_kia_v0_entry = {
    .name = SUBGHZ_PROTOCOL_KIA_V0_NAME, .encoder = &enc_kia_v0_vt};
static const FlipperAppPluginDescriptor enc_kia_v0_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_kia_v0_entry};
const FlipperAppPluginDescriptor* enc_kia_v0_ep(void) {
    return &enc_kia_v0_descriptor;
}

/* enc_mercedes_v1.fal : SD encoder for mercedes_v1 (externalized 2026-12-12). */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_mercedes_v1 enc_mercedes_v1__subghz_protocol_mercedes_v1
#define subghz_protocol_encoder_mercedes_v1_alloc \
    enc_mercedes_v1__subghz_protocol_encoder_mercedes_v1_alloc
#define subghz_protocol_encoder_mercedes_v1_deserialize \
    enc_mercedes_v1__subghz_protocol_encoder_mercedes_v1_deserialize
#define subghz_protocol_encoder_mercedes_v1_free \
    enc_mercedes_v1__subghz_protocol_encoder_mercedes_v1_free
#define subghz_protocol_encoder_mercedes_v1_stop \
    enc_mercedes_v1__subghz_protocol_encoder_mercedes_v1_stop
#define subghz_protocol_encoder_mercedes_v1_yield \
    enc_mercedes_v1__subghz_protocol_encoder_mercedes_v1_yield
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <string.h>
#include <lib/subghz/protocols/mercedes_v1.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>

#define MERCEDES_V1_TE_US            50
#define MERCEDES_V1_PAYLOAD_BITS     122
#define MERCEDES_V1_CNT_MASK         0x3FFU
#define MERCEDES_V1_PREAMBLE_TX_BITS 561
#define MERCEDES_V1_REPEAT_DEFAULT   4
#define MERCEDES_V1_REPEAT_GAP_US    50000
#define MERCEDES_V1_UPLOAD_CAPACITY  3072
#define MERCEDES_V1_BTN_LOCK         0U
#define MERCEDES_V1_BTN_UNLOCK       1U
#define MERCEDES_V1_BTN_MAX          2

struct SubGhzProtocolEncoderMercedesV1 {
    SubGhzProtocolEncoderBase base;

    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;
};

static bool mercedes_v1_get_bit(uint64_t hi, uint64_t lo, uint8_t i) {
    if(i < 64) {
        return (hi >> (63U - i)) & 1U;
    }
    return (lo >> (63U - (i - 64U))) & 1U;
}

static void mercedes_v1_set_bit(uint64_t* hi, uint64_t* lo, uint8_t i, bool value) {
    if(i < 64) {
        uint64_t mask = 1ULL << (63U - i);
        if(value) {
            *hi |= mask;
        } else {
            *hi &= ~mask;
        }
    } else {
        uint64_t mask = 1ULL << (63U - (i - 64U));
        if(value) {
            *lo |= mask;
        } else {
            *lo &= ~mask;
        }
    }
}

static uint16_t mercedes_v1_bits(uint64_t hi, uint64_t lo, uint8_t start, uint8_t len) {
    uint16_t value = 0;
    for(uint8_t i = 0; i < len; i++) {
        value =
            (uint16_t)((value << 1) | (mercedes_v1_get_bit(hi, lo, (uint8_t)(start + i)) ? 1U : 0U));
    }
    return value;
}

static uint32_t mercedes_v1_get_counter(uint64_t hi, uint64_t lo) {
    uint32_t cnt = mercedes_v1_get_bit(hi, lo, 48) ? 0x200UL : 0UL;
    if(mercedes_v1_get_bit(hi, lo, 49)) cnt |= 0x100UL;
    for(uint8_t k = 0; k < 8; k++) {
        if(mercedes_v1_get_bit(hi, lo, (uint8_t)(57 + k))) {
            cnt |= (1UL << k);
        }
    }
    return cnt & MERCEDES_V1_CNT_MASK;
}

static void mercedes_v1_set_counter(uint64_t* hi, uint64_t* lo, uint32_t cnt) {
    cnt &= MERCEDES_V1_CNT_MASK;
    mercedes_v1_set_bit(hi, lo, 48, cnt & 0x200UL);
    mercedes_v1_set_bit(hi, lo, 49, cnt & 0x100UL);
    for(uint8_t k = 0; k < 8; k++) {
        mercedes_v1_set_bit(hi, lo, (uint8_t)(57 + k), (cnt >> k) & 1U);
    }
}

/* serial/btn/cnt are re-derived from data/data_2 every time they're needed. The "repeat"
 * flag (bit 13) and the "hop" payload (bits [67:120]) aren't cached in separate fields. */
static void mercedes_v1_parse_fields(SubGhzBlockGeneric* instance) {
    const uint64_t hi = instance->data;
    const uint64_t lo = instance->data_2;

    instance->serial = ((uint32_t)mercedes_v1_bits(hi, lo, 16, 16) << 16) |
                       mercedes_v1_bits(hi, lo, 32, 16);
    instance->btn = mercedes_v1_get_bit(hi, lo, 1) ? 1 : 0;
    instance->cnt = mercedes_v1_get_counter(hi, lo);
    instance->data_count_bit = MERCEDES_V1_PAYLOAD_BITS;
}

/* The inverse of mercedes_v1_parse_fields()'s button/counter extraction: keeps every other
 * bit (the "repeat" flag, the hop payload) exactly as data/data_2 already have it. */
static void mercedes_v1_rebuild_payload(SubGhzBlockGeneric* instance) {
    uint64_t hi = instance->data;
    uint64_t lo = instance->data_2;
    const bool type_bit = instance->btn & 1U;
    const bool state_bit = mercedes_v1_get_bit(hi, lo, 2);

    mercedes_v1_set_bit(&hi, &lo, 0, true);
    mercedes_v1_set_bit(&hi, &lo, 1, type_bit);
    mercedes_v1_set_bit(&hi, &lo, 3, !(type_bit ^ state_bit));
    mercedes_v1_set_counter(&hi, &lo, instance->cnt);
    mercedes_v1_set_bit(&hi, &lo, 121, true);

    instance->data = hi;
    instance->data_2 = lo;
    instance->data_count_bit = MERCEDES_V1_PAYLOAD_BITS;
}

static uint8_t mercedes_v1_get_btn_code(void) {
    switch(subghz_custom_btn_get()) {
    case SUBGHZ_CUSTOM_BTN_UP:
        return MERCEDES_V1_BTN_UNLOCK;
    case SUBGHZ_CUSTOM_BTN_DOWN:
        return MERCEDES_V1_BTN_LOCK;
    default:
        return subghz_custom_btn_get_original() & 1U;
    }
}

static size_t
    mercedes_v1_emit_merge(LevelDuration* up, size_t i, size_t cap, bool level, uint32_t us) {
    if(i > 0 && level_duration_get_level(up[i - 1]) == level) {
        uint32_t prev = level_duration_get_duration(up[i - 1]);
        up[i - 1] = level_duration_make(level, prev + us);
        return i;
    }
    if(i < cap) up[i++] = level_duration_make(level, us);
    return i;
}

static size_t mercedes_v1_emit_bit(LevelDuration* up, size_t i, size_t cap, bool bit_value) {
    if(bit_value) {
        i = mercedes_v1_emit_merge(up, i, cap, true, MERCEDES_V1_TE_US);
        i = mercedes_v1_emit_merge(up, i, cap, false, MERCEDES_V1_TE_US);
    } else {
        i = mercedes_v1_emit_merge(up, i, cap, false, MERCEDES_V1_TE_US);
        i = mercedes_v1_emit_merge(up, i, cap, true, MERCEDES_V1_TE_US);
    }
    return i;
}

static bool mercedes_v1_air_bit(uint64_t hi, uint64_t lo, uint8_t i) {
    return !mercedes_v1_get_bit(hi, lo, i);
}

static size_t mercedes_v1_emit_burst(
    LevelDuration* up,
    size_t i,
    size_t cap,
    const SubGhzBlockGeneric* generic) {
    for(uint16_t n = 0; n < MERCEDES_V1_PREAMBLE_TX_BITS; n++) {
        i = mercedes_v1_emit_bit(up, i, cap, true);
    }
    for(uint8_t bit = 0; bit < MERCEDES_V1_PAYLOAD_BITS; bit++) {
        i = mercedes_v1_emit_bit(up, i, cap, mercedes_v1_air_bit(generic->data, generic->data_2, bit));
    }
    return i;
}

static bool mercedes_v1_get_upload(SubGhzProtocolEncoderMercedesV1* instance) {
    LevelDuration* up = instance->encoder.upload;
    const size_t cap = MERCEDES_V1_UPLOAD_CAPACITY;
    size_t index = 0;

    subghz_block_generic_advance_counter(&instance->generic.cnt, MERCEDES_V1_CNT_MASK);

    subghz_custom_btn_set_original_if_unset(instance->generic.btn);
    subghz_custom_btn_set_max(MERCEDES_V1_BTN_MAX);
    uint8_t btn = mercedes_v1_get_btn_code();
    subghz_block_generic_global_button_override_get(&btn);
    instance->generic.btn = btn & 1U;

    mercedes_v1_rebuild_payload(&instance->generic);

    index = mercedes_v1_emit_burst(up, index, cap, &instance->generic);
    index = mercedes_v1_emit_merge(up, index, cap, false, MERCEDES_V1_REPEAT_GAP_US);

    instance->encoder.size_upload = index;
    return index > 0 && index < cap;
}

void* subghz_protocol_encoder_mercedes_v1_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolEncoderMercedesV1* instance = malloc(sizeof(SubGhzProtocolEncoderMercedesV1));
    memset(instance, 0, sizeof(SubGhzProtocolEncoderMercedesV1));
    instance->base.protocol = &subghz_protocol_mercedes_v1;
    instance->generic.protocol_name = instance->base.protocol->name;
    instance->encoder.repeat = MERCEDES_V1_REPEAT_DEFAULT;
    instance->encoder.size_upload = MERCEDES_V1_UPLOAD_CAPACITY;
    instance->encoder.upload = malloc(instance->encoder.size_upload * sizeof(LevelDuration));
    instance->encoder.is_running = false;
    return instance;
}

void subghz_protocol_encoder_mercedes_v1_free(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderMercedesV1* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

SubGhzProtocolStatus
    subghz_protocol_encoder_mercedes_v1_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolEncoderMercedesV1* instance = context;

    SubGhzProtocolStatus ret = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, MERCEDES_V1_PAYLOAD_BITS);
    if(ret != SubGhzProtocolStatusOk) return ret;

    /* The generic deserialize above only reads "Key" (the high 64 bits) into data - data_2
     * (the low 64) is this protocol's own "Data" field, same convention as beninca_arc.c. */
    uint8_t lo_bytes[sizeof(uint64_t)] = {0};
    if(!flipper_format_rewind(flipper_format) ||
       !flipper_format_read_hex(flipper_format, "Data", lo_bytes, sizeof(lo_bytes))) {
        return SubGhzProtocolStatusErrorParserOthers;
    }
    instance->generic.data_2 = 0;
    for(size_t i = 0; i < sizeof(lo_bytes); i++) {
        instance->generic.data_2 = (instance->generic.data_2 << 8) | lo_bytes[i];
    }

    mercedes_v1_parse_fields(&instance->generic);
    subghz_custom_btn_set_original_if_unset(instance->generic.btn);
    subghz_custom_btn_set_max(MERCEDES_V1_BTN_MAX);

    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Repeat", (uint32_t*)&instance->encoder.repeat, 1);
    instance->encoder.front = 0;

    if(!mercedes_v1_get_upload(instance)) return SubGhzProtocolStatusErrorEncoderGetUpload;

    /* Persist the advanced frame back - without this, a second press in the same
     * Transmitter session would keep re-deriving from the originally captured counter and
     * never actually advance. */
    uint8_t hi_bytes[sizeof(uint64_t)] = {0};
    for(size_t i = 0; i < sizeof(hi_bytes); i++) {
        hi_bytes[sizeof(hi_bytes) - i - 1] =
            (uint8_t)((instance->generic.data >> (i * 8)) & 0xFFU);
    }
    flipper_format_rewind(flipper_format);
    if(!flipper_format_insert_or_update_hex(flipper_format, "Key", hi_bytes, sizeof(hi_bytes))) {
        return SubGhzProtocolStatusErrorParserOthers;
    }
    for(size_t i = 0; i < sizeof(lo_bytes); i++) {
        lo_bytes[sizeof(lo_bytes) - i - 1] =
            (uint8_t)((instance->generic.data_2 >> (i * 8)) & 0xFFU);
    }
    flipper_format_rewind(flipper_format);
    if(!flipper_format_insert_or_update_hex(flipper_format, "Data", lo_bytes, sizeof(lo_bytes))) {
        return SubGhzProtocolStatusErrorParserOthers;
    }

    instance->encoder.is_running = true;
    return SubGhzProtocolStatusOk;
}

void subghz_protocol_encoder_mercedes_v1_stop(void* context) {
    SubGhzProtocolEncoderMercedesV1* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
}

LevelDuration subghz_protocol_encoder_mercedes_v1_yield(void* context) {
    SubGhzProtocolEncoderMercedesV1* instance = context;
    if(instance->encoder.repeat == 0 || !instance->encoder.is_running ||
       instance->encoder.size_upload == 0) {
        instance->encoder.is_running = false;
        return level_duration_reset();
    }
    LevelDuration ret = instance->encoder.upload[instance->encoder.front];
    if(++instance->encoder.front == instance->encoder.size_upload) {
        if(!subghz_block_generic_global.endless_tx) instance->encoder.repeat--;
        instance->encoder.front = 0;
    }
    return ret;
}

static const SubGhzProtocolEncoder enc_mercedes_v1_vt = {
    .alloc = subghz_protocol_encoder_mercedes_v1_alloc,
    .free = subghz_protocol_encoder_mercedes_v1_free,
    .deserialize = subghz_protocol_encoder_mercedes_v1_deserialize,
    .stop = subghz_protocol_encoder_mercedes_v1_stop,
    .yield = subghz_protocol_encoder_mercedes_v1_yield,
};

const SubGhzProtocol subghz_protocol_mercedes_v1 = {
    .name = SUBGHZ_PROTOCOL_MERCEDES_V1_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_FM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = NULL,
    .encoder = &enc_mercedes_v1_vt,
};

static const SubGhzEncodePluginEntry enc_mercedes_v1_entry = {
    .name = SUBGHZ_PROTOCOL_MERCEDES_V1_NAME, .encoder = &enc_mercedes_v1_vt};
static const FlipperAppPluginDescriptor enc_mercedes_v1_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_mercedes_v1_entry};
const FlipperAppPluginDescriptor* enc_mercedes_v1_ep(void) {
    return &enc_mercedes_v1_descriptor;
}

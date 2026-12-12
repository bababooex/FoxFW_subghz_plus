/* enc_opel_rolling.fal : SD encoder for opel_rolling (externalized 2026-12-12). */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_opel_rolling enc_opel_rolling__subghz_protocol_opel_rolling
#define subghz_protocol_encoder_opel_rolling_alloc \
    enc_opel_rolling__subghz_protocol_encoder_opel_rolling_alloc
#define subghz_protocol_encoder_opel_rolling_free \
    enc_opel_rolling__subghz_protocol_encoder_opel_rolling_free
#define subghz_protocol_encoder_opel_rolling_stop \
    enc_opel_rolling__subghz_protocol_encoder_opel_rolling_stop
#define subghz_protocol_encoder_opel_rolling_yield \
    enc_opel_rolling__subghz_protocol_encoder_opel_rolling_yield
#define subghz_protocol_encoder_opel_rolling_deserialize \
    enc_opel_rolling__subghz_protocol_encoder_opel_rolling_deserialize
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <string.h>
#include <lib/subghz/protocols/opel_rolling.h>
#include <lib/subghz/blocks/const.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <furi.h>
#include <furi_hal.h>

#define OPEL_ROLLING_UNIT 150u
#define OPEL_ROLLING_FRAME_BITS 60u

#define OPEL_ROLLING_UNLOCK 0xAu
#define OPEL_ROLLING_LOCK 0xBu

/* For r = 0..15: which of the six plain nibbles are inverted behind the
 * addition (bit 5 = the first nibble). Mirrors lib/subghz/protocols/opel_rolling.c. */
static const uint8_t opel_rolling_flags[16] = {
    0x15, 0x16, 0x19, 0x1A, 0x25, 0x26, 0x29, 0x2A,
    0x23, 0x2D, 0x27, 0x24, 0x3C, 0x1D, 0x1E, 0x35};

static uint8_t opel_rolling_check(uint64_t value, int nibbles) {
    uint8_t acc = 0;
    for(int i = nibbles - 1; i >= 0; i--) {
        uint8_t nib = (uint8_t)((value >> (4 * i)) & 0xFu);
        acc = (uint8_t)((((acc << 1) | (acc >> 3)) & 0xFu) ^ nib);
    }
    return acc;
}

static bool opel_rolling_fields(SubGhzBlockGeneric* generic, uint64_t frame) {
    uint8_t computed = opel_rolling_check(frame >> 4, 14);
    if((computed ^ 0xFu) != (frame & 0xFu)) return false;

    uint8_t r = (uint8_t)((~(frame >> 4)) & 0xFu);
    uint32_t plain = 0;
    for(int i = 0; i < 6; i++) {
        uint8_t n = (uint8_t)((frame >> (28 - 4 * i)) & 0xFu);
        bool inverted = ((opel_rolling_flags[r] >> (5 - i)) & 1u) != 0;
        uint8_t v = inverted ? (uint8_t)(n ^ 0xFu) : n;
        plain = (plain << 4) | (uint32_t)((v - r) & 0xFu);
    }

    generic->data = frame;
    generic->data_count_bit = OPEL_ROLLING_FRAME_BITS;
    generic->btn = (uint8_t)((frame >> 56) & 0xFu);
    generic->serial = (uint32_t)((frame >> 32) & 0xFFFFFFu);
    generic->cnt = plain & 0xFFFu;
    generic->seed = plain;
    return true;
}

static inline uint8_t opel_rolling_r_of(uint64_t frame) {
    return (uint8_t)((~(frame >> 4)) & 0xFu);
}

static uint64_t opel_rolling_build(uint8_t btn, uint32_t serial, uint32_t plain, uint8_t r) {
    uint64_t frame = ((uint64_t)(btn & 0xFu) << 24) | (uint64_t)(serial & 0xFFFFFFu);
    for(int i = 0; i < 6; i++) {
        uint8_t v = (uint8_t)((((plain >> (20 - 4 * i)) & 0xFu) + r) & 0xFu);
        bool inverted = ((opel_rolling_flags[r & 0xFu] >> (5 - i)) & 1u) != 0;
        uint8_t n = inverted ? (uint8_t)(v ^ 0xFu) : v;
        frame = (frame << 4) | (uint64_t)n;
    }
    frame = (frame << 4) | (uint64_t)((~r) & 0xFu);
    uint8_t chk = opel_rolling_check(frame, 14);
    return (frame << 4) | (uint64_t)(chk ^ 0xFu);
}

#define OPEL_ROLLING_COPIES 3u
#define OPEL_ROLLING_LEAD_FIRST 57u
#define OPEL_ROLLING_LEAD_NEXT 4u
#define OPEL_ROLLING_COPY_GAP 1200u
#define OPEL_ROLLING_FINAL_GAP 10000u
#define OPEL_ROLLING_UPLOAD_CAPACITY \
    (OPEL_ROLLING_COPIES * (2u * OPEL_ROLLING_LEAD_FIRST + 3u + 2u * OPEL_ROLLING_FRAME_BITS + 1u))

typedef struct SubGhzProtocolEncoderOpelRolling {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;
    bool overflow;
} SubGhzProtocolEncoderOpelRolling;

static void
    opel_rolling_emit(SubGhzProtocolEncoderOpelRolling* instance, bool level, uint32_t duration) {
    size_t size = instance->encoder.size_upload;
    LevelDuration* upload = instance->encoder.upload;
    if(size && level_duration_get_level(upload[size - 1]) == level) {
        upload[size - 1] =
            level_duration_make(level, duration + level_duration_get_duration(upload[size - 1]));
    } else if(size < OPEL_ROLLING_UPLOAD_CAPACITY) {
        upload[size] = level_duration_make(level, duration);
        instance->encoder.size_upload++;
    } else {
        instance->overflow = true;
    }
}

static void opel_rolling_transmit(SubGhzProtocolEncoderOpelRolling* instance, uint64_t frame) {
    for(uint32_t copy = 0; copy < OPEL_ROLLING_COPIES; copy++) {
        uint32_t lead = (copy == 0) ? OPEL_ROLLING_LEAD_FIRST : OPEL_ROLLING_LEAD_NEXT;
        for(uint32_t i = 0; i < lead; i++) {
            opel_rolling_emit(instance, true, 2u * OPEL_ROLLING_UNIT);
            opel_rolling_emit(instance, false, 2u * OPEL_ROLLING_UNIT);
        }
        opel_rolling_emit(instance, true, 2u * OPEL_ROLLING_UNIT);
        opel_rolling_emit(instance, false, 4u * OPEL_ROLLING_UNIT);
        opel_rolling_emit(instance, true, 4u * OPEL_ROLLING_UNIT);
        for(int i = OPEL_ROLLING_FRAME_BITS - 1; i >= 0; i--) {
            bool one = ((frame >> i) & 1u) != 0;
            uint32_t half = (one ? 3u : 2u) * OPEL_ROLLING_UNIT;
            opel_rolling_emit(instance, false, half);
            opel_rolling_emit(instance, true, half);
        }
        opel_rolling_emit(
            instance,
            false,
            (copy + 1 < OPEL_ROLLING_COPIES) ? OPEL_ROLLING_COPY_GAP : OPEL_ROLLING_FINAL_GAP);
    }
}

void* subghz_protocol_encoder_opel_rolling_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolEncoderOpelRolling* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_opel_rolling;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_OPEL_ROLLING_NAME;
    instance->encoder.upload = malloc(OPEL_ROLLING_UPLOAD_CAPACITY * sizeof(LevelDuration));
    furi_check(instance->encoder.upload);
    return instance;
}

void subghz_protocol_encoder_opel_rolling_free(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderOpelRolling* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

void subghz_protocol_encoder_opel_rolling_stop(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderOpelRolling* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
}

LevelDuration subghz_protocol_encoder_opel_rolling_yield(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderOpelRolling* instance = context;
    if(!instance->encoder.is_running || !instance->encoder.repeat) {
        instance->encoder.is_running = false;
        return level_duration_reset();
    }
    LevelDuration value = instance->encoder.upload[instance->encoder.front++];
    if(instance->encoder.front == instance->encoder.size_upload) {
        instance->encoder.front = 0;
        if(!subghz_block_generic_global.endless_tx) instance->encoder.repeat--;
    }
    return value;
}

SubGhzProtocolStatus
    subghz_protocol_encoder_opel_rolling_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolEncoderOpelRolling* instance = context;
    subghz_protocol_encoder_opel_rolling_stop(instance);

    SubGhzProtocolStatus status = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, OPEL_ROLLING_FRAME_BITS);
    if(status != SubGhzProtocolStatusOk) return status;
    if(!opel_rolling_fields(&instance->generic, instance->generic.data))
        return SubGhzProtocolStatusErrorParserOthers;

    uint8_t captured_button = instance->generic.btn;
    subghz_custom_btn_set_original_if_unset(captured_button);
    uint8_t button;
    switch(subghz_custom_btn_get()) {
    case SUBGHZ_CUSTOM_BTN_UP:
        button = OPEL_ROLLING_LOCK;
        break;
    case SUBGHZ_CUSTOM_BTN_DOWN:
        button = OPEL_ROLLING_UNLOCK;
        break;
    default:
        button = subghz_custom_btn_get_original();
        break;
    }
    if(button != OPEL_ROLLING_LOCK && button != OPEL_ROLLING_UNLOCK) button = captured_button;

    int32_t mult = furi_hal_subghz_get_rolling_counter_mult();
    uint32_t presses = (mult < 1 || mult > 4096) ? 1u : (uint32_t)mult;
    uint32_t plain = instance->generic.seed;
    uint8_t r = opel_rolling_r_of(instance->generic.data);
    for(uint32_t p = 0; p < presses; p++) {
        plain = (plain & 0xFFF000u) | ((plain + 1u) & 0xFFFu);
        r = (uint8_t)((r + 1u) & 0xFu);
    }
    uint64_t frame = opel_rolling_build(button, instance->generic.serial, plain, r);

    instance->encoder.size_upload = 0;
    instance->overflow = false;
    opel_rolling_transmit(instance, frame);
    if(instance->overflow) return SubGhzProtocolStatusErrorEncoderGetUpload;

    uint32_t repeat = 1;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Repeat", &repeat, 1);
    instance->encoder.repeat = repeat;

    uint8_t key_data[sizeof(uint64_t)] = {0};
    for(size_t i = 0; i < sizeof(uint64_t); i++) {
        key_data[sizeof(uint64_t) - i - 1] = (uint8_t)((frame >> (i * 8)) & 0xFFu);
    }
    flipper_format_rewind(flipper_format);
    if(!flipper_format_insert_or_update_hex(flipper_format, "Key", key_data, sizeof(key_data)))
        return SubGhzProtocolStatusErrorParserOthers;

    opel_rolling_fields(&instance->generic, frame);
    subghz_block_generic_global.current_cnt = instance->generic.cnt;
    subghz_block_generic_global.current_btn = instance->generic.btn;

    instance->encoder.is_running = true;
    return SubGhzProtocolStatusOk;
}

static const SubGhzProtocolEncoder enc_opel_rolling_vt = {
    .alloc = subghz_protocol_encoder_opel_rolling_alloc,
    .free = subghz_protocol_encoder_opel_rolling_free,
    .deserialize = subghz_protocol_encoder_opel_rolling_deserialize,
    .stop = subghz_protocol_encoder_opel_rolling_stop,
    .yield = subghz_protocol_encoder_opel_rolling_yield,
};

const SubGhzProtocol subghz_protocol_opel_rolling = {
    .name = SUBGHZ_PROTOCOL_OPEL_ROLLING_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_AM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = NULL,
    .encoder = &enc_opel_rolling_vt,
};

static const SubGhzEncodePluginEntry enc_opel_rolling_entry = {
    .name = SUBGHZ_PROTOCOL_OPEL_ROLLING_NAME, .encoder = &enc_opel_rolling_vt};
static const FlipperAppPluginDescriptor enc_opel_rolling_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_opel_rolling_entry};
const FlipperAppPluginDescriptor* enc_opel_rolling_ep(void) {
    return &enc_opel_rolling_descriptor;
}

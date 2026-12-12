/* enc_proteco.fal : SD encoder for proteco (externalized 2026-12-12). */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_proteco enc_proteco__subghz_protocol_proteco
#define subghz_protocol_encoder_proteco_alloc enc_proteco__subghz_protocol_encoder_proteco_alloc
#define subghz_protocol_encoder_proteco_free enc_proteco__subghz_protocol_encoder_proteco_free
#define subghz_protocol_encoder_proteco_stop enc_proteco__subghz_protocol_encoder_proteco_stop
#define subghz_protocol_encoder_proteco_yield enc_proteco__subghz_protocol_encoder_proteco_yield
#define subghz_protocol_encoder_proteco_deserialize \
    enc_proteco__subghz_protocol_encoder_proteco_deserialize
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <lib/subghz/protocols/proteco.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/custom_btn_i.h>

#define PROTECO_TE_SHORT     440u
#define PROTECO_TE_LONG      880u
#define PROTECO_BITS         24u
#define PROTECO_BTN_MASK     0x3u
#define PROTECO_TX_REPEAT    10u
#define PROTECO_FRAME_PULSES (PROTECO_BITS * 2u + 2u)
#define PROTECO_UPLOAD_CAPACITY (PROTECO_FRAME_PULSES * PROTECO_TX_REPEAT)

/* subghz_protocol_proteco_btn: raw low 2 bits -> button 1..4 (so 0 keeps its
 * "no button seen yet" meaning). Raw 2 = A (the gate), raw 0 = B, raw 1 = C -
 * a TX3's real buttons; raw 3 = button 4, unverified (no sample seen). */
static const uint8_t proteco_btn[4] = {2, 3, 1, 4};
/* The inverse: button 1..4 -> raw low 2 bits. */
static const uint8_t proteco_btn_raw[5] = {0, 2, 0, 1, 3};

typedef struct SubGhzProtocolEncoderProteco {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;
    bool overflow;
} SubGhzProtocolEncoderProteco;

static void proteco_fields(SubGhzBlockGeneric* generic, uint64_t data) {
    data &= 0xFFFFFFu;
    generic->data = data;
    generic->data_count_bit = PROTECO_BITS;
    generic->serial = (uint32_t)((data >> 2) & 0x3FFFFFu);
    generic->btn = proteco_btn[data & PROTECO_BTN_MASK];
}

/* The code sent for a given button: 1..=4 rewrites the low 2 bits, anything
 * else (0, or an unknown value) keeps the captured code unchanged. */
static uint64_t proteco_with_button(uint64_t data, uint8_t button) {
    if(button >= 1 && button <= 4) {
        return (data & ~(uint64_t)PROTECO_BTN_MASK) | proteco_btn_raw[button];
    }
    return data;
}

static void proteco_emit(SubGhzProtocolEncoderProteco* instance, bool level, uint32_t duration) {
    size_t size = instance->encoder.size_upload;
    LevelDuration* upload = instance->encoder.upload;
    if(size && level_duration_get_level(upload[size - 1]) == level) {
        upload[size - 1] =
            level_duration_make(level, duration + level_duration_get_duration(upload[size - 1]));
    } else if(size < PROTECO_UPLOAD_CAPACITY) {
        upload[size] = level_duration_make(level, duration);
        instance->encoder.size_upload++;
    } else {
        instance->overflow = true;
    }
}

/* One frame: guard, start bit, 24 cells MSB-first. The guard doubles as the
 * previous copy's closing gap, so TX_REPEAT copies of just this is the full
 * held-button transmission - no extra gap needed between copies. */
static void proteco_build_frame(SubGhzProtocolEncoderProteco* instance, uint64_t data) {
    proteco_emit(instance, false, PROTECO_TE_SHORT * 41u / 2u);
    proteco_emit(instance, true, PROTECO_TE_SHORT);
    for(int i = PROTECO_BITS - 1; i >= 0; i--) {
        bool one = ((data >> i) & 1u) != 0;
        proteco_emit(instance, false, one ? PROTECO_TE_LONG : PROTECO_TE_SHORT);
        proteco_emit(instance, true, one ? PROTECO_TE_SHORT : PROTECO_TE_LONG);
    }
}

void* subghz_protocol_encoder_proteco_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolEncoderProteco* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_proteco;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_PROTECO_NAME;
    instance->encoder.upload = malloc(PROTECO_UPLOAD_CAPACITY * sizeof(LevelDuration));
    furi_check(instance->encoder.upload);
    return instance;
}

void subghz_protocol_encoder_proteco_free(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderProteco* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

void subghz_protocol_encoder_proteco_stop(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderProteco* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
}

LevelDuration subghz_protocol_encoder_proteco_yield(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderProteco* instance = context;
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
    subghz_protocol_encoder_proteco_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolEncoderProteco* instance = context;
    subghz_protocol_encoder_proteco_stop(instance);

    SubGhzProtocolStatus status = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, PROTECO_BITS);
    if(status != SubGhzProtocolStatusOk) return status;

    uint8_t captured_button = proteco_btn[instance->generic.data & PROTECO_BTN_MASK];
    subghz_custom_btn_set_original_if_unset(captured_button);
    uint8_t button;
    switch(subghz_custom_btn_get()) {
    case SUBGHZ_CUSTOM_BTN_UP:
        button = 1; /* A */
        break;
    case SUBGHZ_CUSTOM_BTN_DOWN:
        button = 2; /* B */
        break;
    case SUBGHZ_CUSTOM_BTN_LEFT:
        button = 3; /* C */
        break;
    case SUBGHZ_CUSTOM_BTN_RIGHT:
        button = 4; /* unverified 4th code */
        break;
    default:
        button = subghz_custom_btn_get_original();
        break;
    }
    uint64_t data = proteco_with_button(instance->generic.data, button);

    instance->encoder.size_upload = 0;
    instance->overflow = false;
    for(uint32_t copy = 0; copy < PROTECO_TX_REPEAT; copy++) {
        proteco_build_frame(instance, data);
    }
    if(instance->overflow) return SubGhzProtocolStatusErrorEncoderGetUpload;

    uint32_t repeat = 1;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Repeat", &repeat, 1);
    instance->encoder.repeat = repeat;

    proteco_fields(&instance->generic, data);
    subghz_block_generic_global.current_btn = instance->generic.btn;

    instance->encoder.is_running = true;
    return SubGhzProtocolStatusOk;
}

static const SubGhzProtocolEncoder enc_proteco_vt = {
    .alloc = subghz_protocol_encoder_proteco_alloc,
    .free = subghz_protocol_encoder_proteco_free,
    .deserialize = subghz_protocol_encoder_proteco_deserialize,
    .stop = subghz_protocol_encoder_proteco_stop,
    .yield = subghz_protocol_encoder_proteco_yield,
};

const SubGhzProtocol subghz_protocol_proteco = {
    .name = SUBGHZ_PROTOCOL_PROTECO_NAME,
    .type = SubGhzProtocolTypeStatic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_AM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = NULL,
    .encoder = &enc_proteco_vt,
};

static const SubGhzEncodePluginEntry enc_proteco_entry = {
    .name = SUBGHZ_PROTOCOL_PROTECO_NAME, .encoder = &enc_proteco_vt};
static const FlipperAppPluginDescriptor enc_proteco_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_proteco_entry};
const FlipperAppPluginDescriptor* enc_proteco_ep(void) {
    return &enc_proteco_descriptor;
}

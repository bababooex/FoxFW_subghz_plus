/* enc_freezer.fal : SD encoder for freezer (externalized 2026-12-12). */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_freezer enc_freezer__subghz_protocol_freezer
#define subghz_protocol_encoder_freezer_alloc enc_freezer__subghz_protocol_encoder_freezer_alloc
#define subghz_protocol_encoder_freezer_free enc_freezer__subghz_protocol_encoder_freezer_free
#define subghz_protocol_encoder_freezer_stop enc_freezer__subghz_protocol_encoder_freezer_stop
#define subghz_protocol_encoder_freezer_yield enc_freezer__subghz_protocol_encoder_freezer_yield
#define subghz_protocol_encoder_freezer_deserialize \
    enc_freezer__subghz_protocol_encoder_freezer_deserialize
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <lib/subghz/protocols/freezer.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>

#define FREEZER_TE_SHORT  250u
#define FREEZER_TE_LONG   500u
#define FREEZER_BITS      24u
#define FREEZER_GAP_DURATION (FREEZER_TE_SHORT * 36u)
#define FREEZER_TX_REPEAT 3u
#define FREEZER_FRAME_PULSES (FREEZER_BITS * 2u + 2u)
#define FREEZER_UPLOAD_CAPACITY (FREEZER_FRAME_PULSES * FREEZER_TX_REPEAT)

typedef struct SubGhzProtocolEncoderFreezer {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;
    bool overflow;
} SubGhzProtocolEncoderFreezer;

static void freezer_emit(SubGhzProtocolEncoderFreezer* instance, bool level, uint32_t duration) {
    size_t size = instance->encoder.size_upload;
    LevelDuration* upload = instance->encoder.upload;
    if(size && level_duration_get_level(upload[size - 1]) == level) {
        upload[size - 1] =
            level_duration_make(level, duration + level_duration_get_duration(upload[size - 1]));
    } else if(size < FREEZER_UPLOAD_CAPACITY) {
        upload[size] = level_duration_make(level, duration);
        instance->encoder.size_upload++;
    } else {
        instance->overflow = true;
    }
}

static void freezer_build_frame(SubGhzProtocolEncoderFreezer* instance, uint64_t data) {
    freezer_emit(instance, true, FREEZER_TE_SHORT);
    for(int i = FREEZER_BITS - 1; i >= 0; i--) {
        bool one = ((data >> i) & 1u) != 0;
        freezer_emit(instance, false, one ? FREEZER_TE_SHORT : FREEZER_TE_LONG);
        freezer_emit(instance, true, one ? FREEZER_TE_LONG : FREEZER_TE_SHORT);
    }
    freezer_emit(instance, false, FREEZER_GAP_DURATION);
}

void* subghz_protocol_encoder_freezer_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolEncoderFreezer* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_freezer;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_FREEZER_NAME;
    instance->encoder.upload = malloc(FREEZER_UPLOAD_CAPACITY * sizeof(LevelDuration));
    furi_check(instance->encoder.upload);
    return instance;
}

void subghz_protocol_encoder_freezer_free(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderFreezer* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

void subghz_protocol_encoder_freezer_stop(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderFreezer* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
}

LevelDuration subghz_protocol_encoder_freezer_yield(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderFreezer* instance = context;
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
    subghz_protocol_encoder_freezer_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolEncoderFreezer* instance = context;
    subghz_protocol_encoder_freezer_stop(instance);

    SubGhzProtocolStatus status = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, FREEZER_BITS);
    if(status != SubGhzProtocolStatusOk) return status;

    instance->encoder.size_upload = 0;
    instance->overflow = false;
    for(uint32_t copy = 0; copy < FREEZER_TX_REPEAT; copy++) {
        freezer_build_frame(instance, instance->generic.data);
    }
    if(instance->overflow) return SubGhzProtocolStatusErrorEncoderGetUpload;

    uint32_t repeat = 1;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Repeat", &repeat, 1);
    instance->encoder.repeat = repeat;

    instance->encoder.is_running = true;
    return SubGhzProtocolStatusOk;
}

static const SubGhzProtocolEncoder enc_freezer_vt = {
    .alloc = subghz_protocol_encoder_freezer_alloc,
    .free = subghz_protocol_encoder_freezer_free,
    .deserialize = subghz_protocol_encoder_freezer_deserialize,
    .stop = subghz_protocol_encoder_freezer_stop,
    .yield = subghz_protocol_encoder_freezer_yield,
};

const SubGhzProtocol subghz_protocol_freezer = {
    .name = SUBGHZ_PROTOCOL_FREEZER_NAME,
    .type = SubGhzProtocolTypeStatic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_AM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = NULL,
    .encoder = &enc_freezer_vt,
};

static const SubGhzEncodePluginEntry enc_freezer_entry = {
    .name = SUBGHZ_PROTOCOL_FREEZER_NAME, .encoder = &enc_freezer_vt};
static const FlipperAppPluginDescriptor enc_freezer_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_freezer_entry};
const FlipperAppPluginDescriptor* enc_freezer_ep(void) {
    return &enc_freezer_descriptor;
}

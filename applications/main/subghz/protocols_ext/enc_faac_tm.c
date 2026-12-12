/* enc_faac_tm.fal : SD encoder for faac_tm (externalized 2026-12-12). */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_faac_tm              enc_faac_tm__subghz_protocol_faac_tm
#define subghz_protocol_encoder_faac_tm_alloc enc_faac_tm__subghz_protocol_encoder_faac_tm_alloc
#define subghz_protocol_encoder_faac_tm_free  enc_faac_tm__subghz_protocol_encoder_faac_tm_free
#define subghz_protocol_encoder_faac_tm_stop  enc_faac_tm__subghz_protocol_encoder_faac_tm_stop
#define subghz_protocol_encoder_faac_tm_yield enc_faac_tm__subghz_protocol_encoder_faac_tm_yield
#define subghz_protocol_encoder_faac_tm_deserialize \
    enc_faac_tm__subghz_protocol_encoder_faac_tm_deserialize

#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>

#include <lib/subghz/protocols/faac_tm.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/math.h>

#include <furi.h>
#include <stdlib.h>

#define FAAC_TM_TE_SHORT  400u
#define FAAC_TM_BITS      12u
#define FAAC_TM_HEADER_TE 35u
/* A key file's TE field is used only strictly between these - out of range
 * (including the "Add Manually" sentinel 0) falls back to the nominal Te. */
#define FAAC_TM_TE_MIN 100u
#define FAAC_TM_TE_MAX 1000u
#define FAAC_TM_TX_REPEAT 3u
#define FAAC_TM_FRAME_PULSES (FAAC_TM_BITS * 2u + 2u)
#define FAAC_TM_UPLOAD_CAPACITY (FAAC_TM_FRAME_PULSES * FAAC_TM_TX_REPEAT)

typedef struct {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;
    uint32_t measured_te;
    bool overflow;
} SubGhzProtocolEncoderFaacTm;

/* the nominal rate unless a key's TE is strictly between FAAC_TM_TE_MIN and FAAC_TM_TE_MAX. */
static uint32_t faac_tm_tx_te(uint32_t te) {
    return (te > FAAC_TM_TE_MIN && te < FAAC_TM_TE_MAX) ? te : FAAC_TM_TE_SHORT;
}

static void faac_tm_emit(SubGhzProtocolEncoderFaacTm* instance, bool level, uint32_t duration) {
    size_t size = instance->encoder.size_upload;
    LevelDuration* upload = instance->encoder.upload;
    if(size && level_duration_get_level(upload[size - 1]) == level) {
        upload[size - 1] =
            level_duration_make(level, duration + level_duration_get_duration(upload[size - 1]));
    } else if(size < FAAC_TM_UPLOAD_CAPACITY) {
        upload[size] = level_duration_make(level, duration);
        instance->encoder.size_upload++;
    } else {
        instance->overflow = true;
    }
}

static void faac_tm_build_frame(SubGhzProtocolEncoderFaacTm* instance, uint64_t data, uint32_t te) {
    faac_tm_emit(instance, false, te * FAAC_TM_HEADER_TE);
    faac_tm_emit(instance, true, te);
    for(int i = FAAC_TM_BITS - 1; i >= 0; i--) {
        bool one = ((data >> i) & 1u) != 0;
        faac_tm_emit(instance, false, one ? te : te * 2u);
        faac_tm_emit(instance, true, one ? te * 2u : te);
    }
}

void* subghz_protocol_encoder_faac_tm_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolEncoderFaacTm* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_faac_tm;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_FAAC_TM_NAME;
    instance->encoder.upload = malloc(FAAC_TM_UPLOAD_CAPACITY * sizeof(LevelDuration));
    furi_check(instance->encoder.upload);
    return instance;
}

void subghz_protocol_encoder_faac_tm_free(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderFaacTm* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

void subghz_protocol_encoder_faac_tm_stop(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderFaacTm* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
}

LevelDuration subghz_protocol_encoder_faac_tm_yield(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderFaacTm* instance = context;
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
    subghz_protocol_encoder_faac_tm_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolEncoderFaacTm* instance = context;
    subghz_protocol_encoder_faac_tm_stop(instance);

    SubGhzProtocolStatus status = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, FAAC_TM_BITS);
    if(status != SubGhzProtocolStatusOk) return status;

    uint32_t stored_te = 0;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "TE", &stored_te, 1);
    uint32_t te = faac_tm_tx_te(stored_te);
    instance->measured_te = te;

    instance->encoder.size_upload = 0;
    instance->overflow = false;
    for(uint32_t copy = 0; copy < FAAC_TM_TX_REPEAT; copy++) {
        faac_tm_build_frame(instance, instance->generic.data, te);
    }
    if(instance->overflow) return SubGhzProtocolStatusErrorEncoderGetUpload;

    uint32_t repeat = 1;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Repeat", &repeat, 1);
    instance->encoder.repeat = repeat;

    instance->encoder.is_running = true;
    return SubGhzProtocolStatusOk;
}

static const SubGhzProtocolEncoder enc_faac_tm_vt = {
    .alloc = subghz_protocol_encoder_faac_tm_alloc,
    .free = subghz_protocol_encoder_faac_tm_free,
    .deserialize = subghz_protocol_encoder_faac_tm_deserialize,
    .stop = subghz_protocol_encoder_faac_tm_stop,
    .yield = subghz_protocol_encoder_faac_tm_yield,
};

const SubGhzProtocol subghz_protocol_faac_tm = {
    .name = SUBGHZ_PROTOCOL_FAAC_TM_NAME,
    .type = SubGhzProtocolTypeStatic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_868 | SubGhzProtocolFlag_AM |
            SubGhzProtocolFlag_Decodable | SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save |
            SubGhzProtocolFlag_Send,
    .decoder = NULL,
    .encoder = &enc_faac_tm_vt,
};

static const SubGhzEncodePluginEntry enc_faac_tm_entry = {
    .name = SUBGHZ_PROTOCOL_FAAC_TM_NAME, .encoder = &enc_faac_tm_vt};
static const FlipperAppPluginDescriptor enc_faac_tm_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_faac_tm_entry};
const FlipperAppPluginDescriptor* enc_faac_tm_ep(void) {
    return &enc_faac_tm_descriptor;
}

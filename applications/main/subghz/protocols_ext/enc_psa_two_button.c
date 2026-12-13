/* enc_psa_two_button.fal : SD encoder for psa_two_button. Replays the captured frame, or sends the
 * next rolling code when the table deciphers it (2026-12-13). */
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <string.h>
#include <lib/subghz/protocols/psa_two_button.h>
#include <lib/subghz/protocols/psa_two_button_cipher.h>
#include <lib/subghz/blocks/const.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>

#define TAG "SubGhzProtocolPsaTwoButton"

#define PSA_2BTN_TE           207u
#define PSA_2BTN_FRAME_BITS   76u
#define PSA_2BTN_PAUSE_US     6900u
#define PSA_2BTN_END_US       2500u
#define PSA_2BTN_LEADIN_US    78000u
#define PSA_2BTN_TX_COPIES    3u
#define PSA_2BTN_REPEAT_US    240000u
#define PSA_2BTN_UPLOAD_SIZE  ((2u + 2u * PSA_2BTN_FRAME_BITS + 2u) * PSA_2BTN_TX_COPIES + 2u)

struct SubGhzProtocolEncoderPsaTwoButton {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;
};

static void* subghz_protocol_encoder_psa_two_button_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    struct SubGhzProtocolEncoderPsaTwoButton* instance =
        malloc(sizeof(struct SubGhzProtocolEncoderPsaTwoButton));
    instance->encoder.repeat = 1;
    instance->encoder.size_upload = PSA_2BTN_UPLOAD_SIZE;
    instance->encoder.upload = malloc(instance->encoder.size_upload * sizeof(LevelDuration));
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
    return instance;
}

static void subghz_protocol_encoder_psa_two_button_free(void* context) {
    furi_assert(context);
    struct SubGhzProtocolEncoderPsaTwoButton* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

static void subghz_protocol_encoder_psa_two_button_stop(void* context) {
    struct SubGhzProtocolEncoderPsaTwoButton* instance = context;
    instance->encoder.is_running = false;
}

static LevelDuration subghz_protocol_encoder_psa_two_button_yield(void* context) {
    struct SubGhzProtocolEncoderPsaTwoButton* instance = context;
    if(instance->encoder.repeat == 0 || !instance->encoder.is_running) {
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

static size_t psa_2btn_emit(LevelDuration* up, size_t i, size_t cap, bool level, uint32_t us) {
    if(i > 0 && level_duration_get_level(up[i - 1]) == level) {
        uint32_t prev = level_duration_get_duration(up[i - 1]);
        up[i - 1] = level_duration_make(level, prev + us);
        return i;
    }
    if(i < cap) up[i++] = level_duration_make(level, us);
    return i;
}

/* One frame: the pause, the half bit of carrier, the 76 Manchester bits (header, button, code;
 * carrier-then-pause is a 1), the closing carrier. */
static size_t psa_2btn_emit_frame(
    LevelDuration* up,
    size_t index,
    size_t cap,
    uint16_t extra,
    uint64_t code) {
    index = psa_2btn_emit(up, index, cap, false, PSA_2BTN_PAUSE_US);
    index = psa_2btn_emit(up, index, cap, true, PSA_2BTN_TE);
    for(int i = 11; i >= 0; i--) {
        bool bit = ((extra >> i) & 1u) != 0u;
        index = psa_2btn_emit(up, index, cap, bit, PSA_2BTN_TE);
        index = psa_2btn_emit(up, index, cap, !bit, PSA_2BTN_TE);
    }
    for(int i = 63; i >= 0; i--) {
        bool bit = ((code >> i) & 1u) != 0u;
        index = psa_2btn_emit(up, index, cap, bit, PSA_2BTN_TE);
        index = psa_2btn_emit(up, index, cap, !bit, PSA_2BTN_TE);
    }
    index = psa_2btn_emit(up, index, cap, true, PSA_2BTN_END_US);
    return index;
}

static bool subghz_protocol_encoder_psa_two_button_get_upload(
    struct SubGhzProtocolEncoderPsaTwoButton* instance,
    uint16_t extra) {
    LevelDuration* up = instance->encoder.upload;
    size_t cap = instance->encoder.size_upload;
    size_t index = 0;
    index = psa_2btn_emit(up, index, cap, true, PSA_2BTN_LEADIN_US);
    for(uint32_t copy = 0; copy < PSA_2BTN_TX_COPIES; copy++) {
        index = psa_2btn_emit_frame(up, index, cap, extra, instance->generic.data);
        if(copy + 1 < PSA_2BTN_TX_COPIES) {
            index = psa_2btn_emit(up, index, cap, false, PSA_2BTN_REPEAT_US);
        }
    }
    instance->encoder.size_upload = index;
    instance->encoder.front = 0;
    return true;
}

static SubGhzProtocolStatus subghz_protocol_encoder_psa_two_button_deserialize(
    void* context,
    FlipperFormat* flipper_format) {
    furi_assert(context);
    struct SubGhzProtocolEncoderPsaTwoButton* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;

    SubGhzProtocolStatus ret =
        subghz_block_generic_deserialize_check_count_bit(&instance->generic, flipper_format, 64);
    if(ret != SubGhzProtocolStatusOk) return ret;

    uint32_t serial = 0xCE;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Serial", &serial, 1);
    uint32_t btn = 0;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Btn", &btn, 1);

    /* Send the next code when the table deciphers the captured one; otherwise replay it. */
    uint16_t counter = 0;
    uint64_t next = 0;
    if(psa_two_button_cipher_decode(instance->generic.data, &counter) &&
       psa_two_button_cipher_next_code(instance->generic.data, &next)) {
        instance->generic.data = next;
        counter = (uint16_t)(counter + 1u);

        /* Persist the advanced code so a repeated send keeps rolling forward. */
        uint8_t key_bytes[8];
        psa_two_button_u64_to_be(instance->generic.data, key_bytes);
        flipper_format_rewind(flipper_format);
        flipper_format_insert_or_update_hex(flipper_format, "Key", key_bytes, 8);
        uint32_t cnt_u32 = counter;
        flipper_format_rewind(flipper_format);
        flipper_format_insert_or_update_uint32(flipper_format, "Cnt", &cnt_u32, 1);
    }

    flipper_format_rewind(flipper_format);
    if(!flipper_format_read_uint32(
           flipper_format, "Repeat", (uint32_t*)&instance->encoder.repeat, 1)) {
        instance->encoder.repeat = 1;
    }

    uint16_t extra = (uint16_t)(((uint16_t)(serial & 0xFFu) << 4u) | (btn & 0x0Fu));
    if(!subghz_protocol_encoder_psa_two_button_get_upload(instance, extra)) {
        return SubGhzProtocolStatusErrorEncoderGetUpload;
    }
    instance->encoder.is_running = true;
    return SubGhzProtocolStatusOk;
}

static const SubGhzProtocolEncoder enc_psa_two_button_vt = {
    .alloc = subghz_protocol_encoder_psa_two_button_alloc,
    .free = subghz_protocol_encoder_psa_two_button_free,
    .deserialize = subghz_protocol_encoder_psa_two_button_deserialize,
    .stop = subghz_protocol_encoder_psa_two_button_stop,
    .yield = subghz_protocol_encoder_psa_two_button_yield,
};

static const SubGhzEncodePluginEntry enc_psa_two_button_entry = {
    .name = SUBGHZ_PROTOCOL_PSA_TWO_BUTTON_NAME,
    .encoder = &enc_psa_two_button_vt};
static const FlipperAppPluginDescriptor enc_psa_two_button_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_psa_two_button_entry};
const FlipperAppPluginDescriptor* enc_psa_two_button_ep(void) {
    return &enc_psa_two_button_descriptor;
}

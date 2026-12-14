/* enc_jlr_v2.fal : SD encoder for jlr_v2. FoxFW2.0 2026-12-14. */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_encoder_jlr_v2_alloc enc_jlr_v2__subghz_protocol_encoder_jlr_v2_alloc
#define subghz_protocol_encoder_jlr_v2_deserialize enc_jlr_v2__subghz_protocol_encoder_jlr_v2_deserialize
#define subghz_protocol_encoder_jlr_v2_free enc_jlr_v2__subghz_protocol_encoder_jlr_v2_free
#define subghz_protocol_encoder_jlr_v2_stop enc_jlr_v2__subghz_protocol_encoder_jlr_v2_stop
#define subghz_protocol_encoder_jlr_v2_yield enc_jlr_v2__subghz_protocol_encoder_jlr_v2_yield
#define subghz_protocol_jlr_v2 enc_jlr_v2__subghz_protocol_jlr_v2
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <string.h>
#include <lib/subghz/protocols/jlr_v2.h>
#include <lib/subghz/blocks/const.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/math.h>
#include <lib/subghz/blocks/custom_btn_i.h>

/* Frame layout and timing: see lib/subghz/protocols/jlr_v2.c's module comment (ported from
   KAT's src/protocols/jlr_v2.rs). Nothing in the frame is secret - the counter and button are
   only XOR-masked with the fob's own ID - so "Send next code" can build a real next frame. */
#define JLR_V2_HALF_US        63U
#define JLR_V2_SYNC_US        2040U
#define JLR_V2_GAP_US         2000U
#define JLR_V2_PREAMBLE_PAIRS 370U
#define JLR_V2_FRAME_BYTES    18U
#define JLR_V2_FRAME_BITS     (JLR_V2_FRAME_BYTES * 8U)
/* One send: preamble pairs, the sync HIGH, one short LOW, the Manchester frame (2 pulses/bit),
   and the trailing gap. */
#define JLR_V2_SEND_LD_COUNT \
    (JLR_V2_PREAMBLE_PAIRS * 2U + 2U + JLR_V2_FRAME_BITS * 2U + 1U)
/* A press is two sends back to back (flags 0x40 then 0x48), as the fob transmits it. */
#define JLR_V2_UPLOAD_CAPACITY (JLR_V2_SEND_LD_COUNT * 2U)

static const uint8_t jlr_v2_press_flags[2] = {0x40U, 0x48U};

typedef struct SubGhzProtocolEncoderJlrV2 SubGhzProtocolEncoderJlrV2;
struct SubGhzProtocolEncoderJlrV2 {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;

    uint8_t id[4];
    uint8_t typ;
    uint8_t aux;
};

#define jlr_v2_crc16(data, len) subghz_protocol_blocks_crc16((data), (len), 0x1021, 0x0000)

/* Mirrors jlr_v2.c's jlr_v2_process_frame, in reverse: builds the 18-byte on-air frame for
   one send from the (already masked-on-ID) button and 16-bit counter field. */
static void jlr_v2_assemble(
    const uint8_t id[4],
    uint8_t typ,
    uint8_t flags,
    uint8_t aux,
    uint8_t button,
    uint16_t ctr16,
    uint8_t out[JLR_V2_FRAME_BYTES]) {
    out[0] = 0xD3;
    out[1] = 0x74;
    out[2] = 0x54;
    out[3] = 0x0E;
    out[4] = typ;
    out[5] = flags;
    out[6] = (uint8_t)(id[0] ^ id[2]);
    out[7] = (uint8_t)(id[1] ^ id[3]);
    out[8] = (uint8_t)(button ^ id[0]);
    out[9] = aux;
    out[10] = (uint8_t)((ctr16 >> 8) ^ id[2]);
    out[11] = (uint8_t)(ctr16 ^ id[3]);
    out[12] = id[0];
    out[13] = id[1];
    out[14] = id[2];
    out[15] = id[3];
    uint16_t crc = jlr_v2_crc16(&out[4], 12);
    out[16] = (uint8_t)(crc >> 8);
    out[17] = (uint8_t)crc;
}

static size_t
    jlr_v2_append_send(LevelDuration* upload, size_t index, const uint8_t frame[JLR_V2_FRAME_BYTES]) {
    for(size_t i = 0; i < JLR_V2_PREAMBLE_PAIRS; i++) {
        upload[index++] = level_duration_make(true, 2 * JLR_V2_HALF_US);
        upload[index++] = level_duration_make(false, 2 * JLR_V2_HALF_US);
    }
    upload[index++] = level_duration_make(true, JLR_V2_SYNC_US);
    upload[index++] = level_duration_make(false, JLR_V2_HALF_US);

    for(size_t byte_idx = 0; byte_idx < JLR_V2_FRAME_BYTES; byte_idx++) {
        uint8_t byte = frame[byte_idx];
        for(int i = 7; i >= 0; i--) {
            bool bit = ((byte >> i) & 1U) != 0U;
            /* HL = 1: a '1' bit is HIGH then LOW, a '0' bit LOW then HIGH. */
            upload[index++] = level_duration_make(bit, JLR_V2_HALF_US);
            upload[index++] = level_duration_make(!bit, JLR_V2_HALF_US);
        }
    }
    upload[index++] = level_duration_make(false, JLR_V2_GAP_US);
    return index;
}

static bool subghz_protocol_encoder_jlr_v2_get_upload(SubGhzProtocolEncoderJlrV2* instance) {
    furi_assert(instance);

    const uint16_t ctr16 = (uint16_t)(instance->generic.cnt << 1);
    size_t index = 0;
    for(size_t send = 0; send < 2; send++) {
        uint8_t frame[JLR_V2_FRAME_BYTES];
        jlr_v2_assemble(
            instance->id,
            instance->typ,
            jlr_v2_press_flags[send],
            instance->aux,
            (uint8_t)instance->generic.btn,
            ctr16,
            frame);
        index = jlr_v2_append_send(instance->encoder.upload, index, frame);
    }
    instance->encoder.size_upload = index;
    instance->encoder.front = 0;
    return true;
}

void* subghz_protocol_encoder_jlr_v2_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);

    SubGhzProtocolEncoderJlrV2* instance = calloc(1, sizeof(SubGhzProtocolEncoderJlrV2));
    furi_check(instance);

    instance->base.protocol = &subghz_protocol_jlr_v2;
    instance->generic.protocol_name = instance->base.protocol->name;
    instance->encoder.size_upload = JLR_V2_UPLOAD_CAPACITY;
    instance->encoder.upload = malloc(instance->encoder.size_upload * sizeof(LevelDuration));
    furi_check(instance->encoder.upload);
    instance->encoder.repeat = 3;
    instance->encoder.front = 0;
    instance->encoder.is_running = false;
    return instance;
}

void subghz_protocol_encoder_jlr_v2_free(void* context) {
    furi_assert(context);
    SubGhzProtocolEncoderJlrV2* instance = context;
    if(instance->encoder.upload) {
        free(instance->encoder.upload);
    }
    free(instance);
}

SubGhzProtocolStatus
    subghz_protocol_encoder_jlr_v2_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_assert(context);
    SubGhzProtocolEncoderJlrV2* instance = context;
    SubGhzProtocolStatus ret = SubGhzProtocolStatusError;

    do {
        ret = subghz_block_generic_deserialize(&instance->generic, flipper_format);
        if(ret != SubGhzProtocolStatusOk) break;

        uint8_t data_bytes[8];
        for(int i = 0; i < 8; i++) {
            data_bytes[i] = (uint8_t)((instance->generic.data >> (56 - 8 * i)) & 0xFFU);
        }
        /* data_bytes[4..8) is the frame's bytes 12..16: the ID. */
        instance->id[0] = data_bytes[4];
        instance->id[1] = data_bytes[5];
        instance->id[2] = data_bytes[6];
        instance->id[3] = data_bytes[7];

        uint8_t data_2_bytes[8] = {0};
        flipper_format_rewind(flipper_format);
        if(flipper_format_read_hex(flipper_format, "Data", data_2_bytes, sizeof(data_2_bytes))) {
            /* data_2_bytes[2..6) is the frame's bytes 4..8: type, flags, folded ID. */
            instance->typ = data_2_bytes[2];
            instance->aux = data_2_bytes[5];
        } else {
            instance->typ = 0x27U;
            instance->aux = 0U;
        }

        uint32_t serial = 0, btn = 0, cnt = 0;
        flipper_format_rewind(flipper_format);
        bool have_all = flipper_format_read_uint32(flipper_format, "Serial", &serial, 1);
        flipper_format_rewind(flipper_format);
        have_all = have_all && flipper_format_read_uint32(flipper_format, "Btn", &btn, 1);
        flipper_format_rewind(flipper_format);
        have_all = have_all && flipper_format_read_uint32(flipper_format, "Cnt", &cnt, 1);
        if(have_all) {
            instance->generic.serial = serial;
            instance->generic.btn = (uint8_t)btn;
            instance->generic.cnt = cnt;
        }

        const uint8_t original_btn = (uint8_t)instance->generic.btn;
        if(subghz_custom_btn_get_original() == 0) {
            subghz_custom_btn_set_original(original_btn);
        }
        subghz_custom_btn_set_max(4);
        uint8_t custom_btn_id = subghz_custom_btn_get();
        if(custom_btn_id != SUBGHZ_CUSTOM_BTN_OK) {
            switch(custom_btn_id) {
            case SUBGHZ_CUSTOM_BTN_UP:
                instance->generic.btn = 0x01U; /* Lock */
                break;
            case SUBGHZ_CUSTOM_BTN_DOWN:
                instance->generic.btn = 0x02U; /* Unlock */
                break;
            case SUBGHZ_CUSTOM_BTN_LEFT:
                instance->generic.btn = 0x04U; /* Trunk */
                break;
            default:
                instance->generic.btn = original_btn;
                break;
            }
        }

        uint32_t override_cnt = 0;
        uint32_t mult = furi_hal_subghz_get_rolling_counter_mult();
        if(mult == 0U) mult = 1U;
        if(subghz_block_generic_global_counter_override_get(&override_cnt)) {
            instance->generic.cnt = override_cnt;
        } else {
            instance->generic.cnt = (uint16_t)(instance->generic.cnt + mult);
        }

        flipper_format_rewind(flipper_format);
        uint32_t cnt_store = instance->generic.cnt;
        flipper_format_insert_or_update_uint32(flipper_format, "Cnt", &cnt_store, 1);

        if(!subghz_protocol_encoder_jlr_v2_get_upload(instance)) {
            ret = SubGhzProtocolStatusErrorEncoderGetUpload;
            break;
        }
        instance->encoder.is_running = true;
        ret = SubGhzProtocolStatusOk;
    } while(false);

    return ret;
}

void subghz_protocol_encoder_jlr_v2_stop(void* context) {
    furi_assert(context);
    SubGhzProtocolEncoderJlrV2* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
}

LevelDuration subghz_protocol_encoder_jlr_v2_yield(void* context) {
    SubGhzProtocolEncoderJlrV2* instance = context;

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

static const SubGhzProtocolEncoder enc_jlr_v2_vt = {
    .alloc = subghz_protocol_encoder_jlr_v2_alloc,
    .free = subghz_protocol_encoder_jlr_v2_free,
    .deserialize = subghz_protocol_encoder_jlr_v2_deserialize,
    .stop = subghz_protocol_encoder_jlr_v2_stop,
    .yield = subghz_protocol_encoder_jlr_v2_yield,
};

/* Plugin-local protocol object: encoder alloc points base.protocol here. */
const SubGhzProtocol subghz_protocol_jlr_v2 = {
    .name = SUBGHZ_PROTOCOL_JLR_V2_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_315 | SubGhzProtocolFlag_433 | SubGhzProtocolFlag_FM |
            SubGhzProtocolFlag_Decodable | SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save |
            SubGhzProtocolFlag_Send,
    .encoder = &enc_jlr_v2_vt,
};

static const SubGhzEncodePluginEntry enc_jlr_v2_entry = {
    .name = SUBGHZ_PROTOCOL_JLR_V2_NAME, .encoder = &enc_jlr_v2_vt};
static const FlipperAppPluginDescriptor enc_jlr_v2_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_jlr_v2_entry};

const FlipperAppPluginDescriptor* enc_jlr_v2_ep(void) {
    return &enc_jlr_v2_descriptor;
}

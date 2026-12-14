#include "jlr_v2.h"

#include <string.h>
#include "common.h"
#include "../blocks/const.h"
#include "../blocks/decoder.h"
#include "../blocks/encoder.h"
#include "../blocks/generic.h"
#include "../blocks/math.h"
#include "../encode_plugin.h"
#include <lib/toolbox/manchester_decoder.h>

#define TAG "SubGhzProtocolJlrV2"

/* Air format (ported from KAT's jlr_v2.rs): 2-FSK Manchester, ~63us half-bit (HL = 1), a
 * ~2.04ms HIGH sync (after a long wake-up preamble we don't need to validate - the sync
 * pulse alone is distinctive enough), then the 18-byte frame below, MSB first.
 *
 * | Bytes | Field |
 * |-------|-------|
 * | 0-2   | D3 74 54 sync |
 * | 3     | 0E length |
 * | 4     | 27 type (26 = older JLR/Ford V1 frame - rejected here, that one is ford_v1.c) |
 * | 5     | flags: 40, +08 second send, +01 repeat (button held) |
 * | 6-7   | folded ID: ID[0]^ID[2], ID[1]^ID[3] |
 * | 8     | button XOR ID[0]: 01 Lock, 02 Unlock, 04 Trunk, 00 release |
 * | 9     | aux byte (04 XOR ID[1] on the one key KAT recorded; preserved as-is) |
 * | 10-11 | 16-bit counter XOR ID[2..4]: +2 a press, bit 0 set on the release frames |
 * | 12-15 | the fob's ID49 transponder ID |
 * | 16-17 | CRC-16/XMODEM (poly 0x1021, start 0) over bytes 4-15 |
 *
 * Nothing here is secret - the counter and button are only XOR-masked with the frame's own
 * ID - so a real "next code" can be built from one capture, unlike the older JLR/Ford V1
 * frame (AES-Feistel enciphered, see ford_v1_jlr.h). */

#define JLR_V2_HALF_US       63U
#define JLR_V2_TE_DELTA      30U
#define JLR_V2_SYNC_US       2040U
#define JLR_V2_SYNC_DELTA    400U
#define JLR_V2_FRAME_BYTES   18U
#define JLR_V2_FRAME_BITS    (JLR_V2_FRAME_BYTES * 8U)
#define JLR_V2_HEADER_TYPE   0x27U

static const SubGhzBlockConst subghz_protocol_jlr_v2_const = {
    .te_short = JLR_V2_HALF_US,
    .te_long = 2U * JLR_V2_HALF_US,
    .te_delta = JLR_V2_TE_DELTA,
    .min_count_bit_for_found = JLR_V2_FRAME_BITS,
};

typedef enum {
    JlrV2DecoderStepReset = 0,
    JlrV2DecoderStepData,
} JlrV2DecoderStep;

struct SubGhzProtocolDecoderJlrV2 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    ManchesterState manchester_state;
    uint8_t raw[JLR_V2_FRAME_BYTES];
    uint8_t byte_count;
    uint8_t partial;
    uint8_t partial_bits;
};

SUBGHZ_ASSERT_DECODER_COMMON_LAYOUT(SubGhzProtocolDecoderJlrV2);

const SubGhzProtocolDecoder subghz_protocol_jlr_v2_decoder = {
    .alloc = subghz_protocol_decoder_jlr_v2_alloc,
    .free = subghz_protocol_decoder_common_free,
    .feed = subghz_protocol_decoder_jlr_v2_feed,
    .reset = subghz_protocol_decoder_jlr_v2_reset,
    .get_hash_data = subghz_protocol_decoder_common_get_hash_data,
    .serialize = subghz_protocol_decoder_jlr_v2_serialize,
    .deserialize = subghz_protocol_decoder_jlr_v2_deserialize,
    .get_string = subghz_protocol_decoder_common_get_string,
};

static const SubGhzEncoderExternal subghz_protocol_jlr_v2_encoder_ext =
    SUBGHZ_ENCODER_EXTERNAL("enc_jlr_v2");

const SubGhzProtocol subghz_protocol_jlr_v2 = {
    .name = SUBGHZ_PROTOCOL_JLR_V2_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_315 | SubGhzProtocolFlag_433 | SubGhzProtocolFlag_FM |
            SubGhzProtocolFlag_Decodable | SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save |
            SubGhzProtocolFlag_Send,
    .decoder = &subghz_protocol_jlr_v2_decoder,
    .encoder = &subghz_protocol_jlr_v2_encoder_ext.vtable,
};

#define jlr_v2_crc16(data, len) subghz_protocol_blocks_crc16((data), (len), 0x1021, 0x0000)

void* subghz_protocol_decoder_jlr_v2_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    return subghz_protocol_decoder_common_alloc(
        sizeof(SubGhzProtocolDecoderJlrV2), &subghz_protocol_jlr_v2);
}

void subghz_protocol_decoder_jlr_v2_reset(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderJlrV2* instance = context;
    instance->decoder.parser_step = JlrV2DecoderStepReset;
    instance->manchester_state = ManchesterStateMid1;
    instance->byte_count = 0;
    instance->partial = 0;
    instance->partial_bits = 0;
    memset(instance->raw, 0, sizeof(instance->raw));
}

/* Unmasks and validates a complete 18-byte frame; fires the callback on success. */
static void jlr_v2_process_frame(SubGhzProtocolDecoderJlrV2* instance) {
    const uint8_t* raw = instance->raw;
    if(raw[0] != 0xD3 || raw[1] != 0x74 || raw[2] != 0x54 || raw[3] != 0x0E ||
       raw[4] != JLR_V2_HEADER_TYPE) {
        return;
    }
    uint16_t calc_crc = jlr_v2_crc16(&raw[4], 12);
    uint16_t recv_crc = ((uint16_t)raw[16] << 8) | raw[17];
    if(calc_crc != recv_crc) return;

    const uint8_t id[4] = {raw[12], raw[13], raw[14], raw[15]};
    uint16_t ctr16_masked = ((uint16_t)raw[10] << 8) | raw[11];
    uint16_t ctr16 = ctr16_masked ^ (((uint16_t)id[2] << 8) | id[3]);

    instance->generic.serial = ((uint32_t)id[0] << 24) | ((uint32_t)id[1] << 16) |
                                ((uint32_t)id[2] << 8) | id[3];
    instance->generic.btn = raw[8] ^ id[0];
    instance->generic.cnt = ctr16 >> 1;

    uint64_t data = 0;
    for(size_t i = 8; i < 16; i++) {
        data = (data << 8) | raw[i];
    }
    uint64_t data_2 = 0;
    for(size_t i = 4; i < 8; i++) {
        data_2 = (data_2 << 8) | raw[i];
    }
    data_2 = (data_2 << 8) | raw[16];
    data_2 = (data_2 << 8) | raw[17];

    instance->generic.data = data;
    instance->generic.data_2 = data_2;
    instance->generic.data_count_bit = JLR_V2_FRAME_BITS;

    instance->decoder.decode_data = instance->generic.data;
    instance->decoder.decode_count_bit = instance->generic.data_count_bit;

    if(instance->base.callback) {
        instance->base.callback(&instance->base, instance->base.context);
    }
}

static void jlr_v2_push_bit(SubGhzProtocolDecoderJlrV2* instance, bool bit) {
    instance->partial = (uint8_t)((instance->partial << 1) | (bit ? 1U : 0U));
    instance->partial_bits++;
    if(instance->partial_bits == 8U) {
        if(instance->byte_count < JLR_V2_FRAME_BYTES) {
            instance->raw[instance->byte_count++] = instance->partial;
        }
        instance->partial = 0;
        instance->partial_bits = 0;
    }
}

void subghz_protocol_decoder_jlr_v2_feed(void* context, bool level, uint32_t duration) {
    furi_check(context);
    SubGhzProtocolDecoderJlrV2* instance = context;

    switch(instance->decoder.parser_step) {
    case JlrV2DecoderStepReset:
        /* The fob's wake-up preamble ends in a single long sync HIGH (~2.04ms) followed by
         * one short LOW; we don't need to validate the preamble itself to find the frame. */
        if(level && DURATION_DIFF(duration, JLR_V2_SYNC_US) < JLR_V2_SYNC_DELTA) {
            instance->decoder.parser_step = JlrV2DecoderStepData;
            instance->manchester_state = ManchesterStateMid1;
            instance->byte_count = 0;
            instance->partial = 0;
            instance->partial_bits = 0;
            memset(instance->raw, 0, sizeof(instance->raw));
        }
        break;

    case JlrV2DecoderStepData: {
        ManchesterEvent event;
        const uint32_t te_short = subghz_protocol_jlr_v2_const.te_short;
        const uint32_t te_long = subghz_protocol_jlr_v2_const.te_long;

        if(DURATION_DIFF(duration, te_short) < JLR_V2_TE_DELTA) {
            event = level ? ManchesterEventShortHigh : ManchesterEventShortLow;
        } else if(DURATION_DIFF(duration, te_long) < JLR_V2_TE_DELTA) {
            event = level ? ManchesterEventLongHigh : ManchesterEventLongLow;
        } else {
            instance->decoder.parser_step = JlrV2DecoderStepReset;
            break;
        }

        bool data_bit;
        if(manchester_advance(
               instance->manchester_state, event, &instance->manchester_state, &data_bit)) {
            jlr_v2_push_bit(instance, data_bit);
            if(instance->byte_count >= JLR_V2_FRAME_BYTES) {
                jlr_v2_process_frame(instance);
                subghz_protocol_decoder_jlr_v2_reset(instance);
            }
        }
        break;
    }
    }
}

SubGhzProtocolStatus subghz_protocol_decoder_jlr_v2_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset) {
    furi_check(context);
    SubGhzProtocolDecoderJlrV2* instance = context;

    SubGhzProtocolStatus ret = subghz_protocol_decoder_common_serialize_data_2(
        instance, flipper_format, preset);
    if(ret != SubGhzProtocolStatusOk) return ret;

    uint32_t serial_w = instance->generic.serial;
    uint32_t btn_w = instance->generic.btn;
    uint32_t cnt_w = instance->generic.cnt;
    flipper_format_rewind(flipper_format);
    if(!flipper_format_insert_or_update_uint32(flipper_format, "Serial", &serial_w, 1) ||
       !flipper_format_rewind(flipper_format) ||
       !flipper_format_insert_or_update_uint32(flipper_format, "Btn", &btn_w, 1) ||
       !flipper_format_rewind(flipper_format) ||
       !flipper_format_insert_or_update_uint32(flipper_format, "Cnt", &cnt_w, 1)) {
        return SubGhzProtocolStatusErrorParserOthers;
    }
    return SubGhzProtocolStatusOk;
}

SubGhzProtocolStatus
    subghz_protocol_decoder_jlr_v2_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolDecoderJlrV2* instance = context;

    SubGhzProtocolStatus ret = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, subghz_protocol_jlr_v2_const.min_count_bit_for_found);
    if(ret != SubGhzProtocolStatusOk) return ret;

    uint8_t data_2_bytes[sizeof(uint64_t)] = {0};
    flipper_format_rewind(flipper_format);
    if(!flipper_format_read_hex(flipper_format, "Data", data_2_bytes, sizeof(data_2_bytes))) {
        return SubGhzProtocolStatusErrorParserOthers;
    }
    uint64_t data_2 = 0;
    for(size_t i = 0; i < sizeof(data_2_bytes); i++) {
        data_2 = (data_2 << 8) | data_2_bytes[i];
    }
    instance->generic.data_2 = data_2;

    uint32_t serial = 0, btn = 0, cnt = 0;
    flipper_format_rewind(flipper_format);
    bool ok = flipper_format_read_uint32(flipper_format, "Serial", &serial, 1);
    flipper_format_rewind(flipper_format);
    ok = ok && flipper_format_read_uint32(flipper_format, "Btn", &btn, 1);
    flipper_format_rewind(flipper_format);
    ok = ok && flipper_format_read_uint32(flipper_format, "Cnt", &cnt, 1);
    if(!ok) return SubGhzProtocolStatusErrorParserOthers;

    instance->generic.serial = serial;
    instance->generic.btn = (uint8_t)btn;
    instance->generic.cnt = cnt;
    instance->generic.data_count_bit = JLR_V2_FRAME_BITS;

    return SubGhzProtocolStatusOk;
}

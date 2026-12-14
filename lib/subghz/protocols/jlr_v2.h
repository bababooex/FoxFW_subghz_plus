#pragma once

#include "base.h"
#include "../blocks/math.h"

/* JLR V2: 2023 Land Rover Defender (L663) ID49/HITAG Pro keyless-entry fob.
 * Ported from KAT's src/protocols/jlr_v2.rs. Not the older JLR/Ford V1 shared protocol
 * (ford_v1.c's AES-Feistel variant) - this is a different, newer, 18-byte frame whose
 * counter and button are only XOR-masked with the fob's own ID (no secret key), so a
 * real "next code" can be built from a single capture. See jlr_v2.c for the frame layout. */
#define SUBGHZ_PROTOCOL_JLR_V2_NAME "JLR V2"

typedef struct SubGhzProtocolDecoderJlrV2 SubGhzProtocolDecoderJlrV2;

extern const SubGhzProtocol subghz_protocol_jlr_v2;

void* subghz_protocol_decoder_jlr_v2_alloc(SubGhzEnvironment* environment);
void subghz_protocol_decoder_jlr_v2_free(void* context);
void subghz_protocol_decoder_jlr_v2_reset(void* context);
void subghz_protocol_decoder_jlr_v2_feed(void* context, bool level, uint32_t duration);
uint8_t subghz_protocol_decoder_jlr_v2_get_hash_data(void* context);
SubGhzProtocolStatus subghz_protocol_decoder_jlr_v2_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset);
SubGhzProtocolStatus
    subghz_protocol_decoder_jlr_v2_deserialize(void* context, FlipperFormat* flipper_format);
void subghz_protocol_decoder_jlr_v2_get_string(void* context, FuriString* output);

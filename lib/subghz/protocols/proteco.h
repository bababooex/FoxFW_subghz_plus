#pragma once

#include "base.h"

// Proteco MOVER gate remotes - 24-bit fixed code (22-bit serial + 2-bit
// button). See proteco.c for the source and timing.
#define SUBGHZ_PROTOCOL_PROTECO_NAME "Proteco"

typedef struct SubGhzProtocolDecoderProteco SubGhzProtocolDecoderProteco;

extern const SubGhzProtocolDecoder subghz_protocol_proteco_decoder;
extern const SubGhzProtocol subghz_protocol_proteco;

/* Encoder: externalized (see applications/main/subghz/protocols_ext/enc_proteco.c, loaded as a
 * "enc_proteco" SD plugin, 2026-12-12); get_string display: externalized the same way as
 * "decode_proteco". Core only keeps the decoder. */

void* subghz_protocol_decoder_proteco_alloc(SubGhzEnvironment* environment);
void subghz_protocol_decoder_proteco_free(void* context);
void subghz_protocol_decoder_proteco_reset(void* context);
void subghz_protocol_decoder_proteco_feed(void* context, bool level, uint32_t duration);
uint8_t subghz_protocol_decoder_proteco_get_hash_data(void* context);
SubGhzProtocolStatus subghz_protocol_decoder_proteco_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset);
SubGhzProtocolStatus
    subghz_protocol_decoder_proteco_deserialize(void* context, FlipperFormat* flipper_format);
void subghz_protocol_decoder_proteco_get_string(void* context, FuriString* output);

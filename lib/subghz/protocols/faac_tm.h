#pragma once

#include "base.h"

// Faac TM - 12-bit DIP-switch fixed code (FAAC TM gate remotes). See
// faac_tm.c for the source and timing.
#define SUBGHZ_PROTOCOL_FAAC_TM_NAME "Faac TM"

typedef struct SubGhzProtocolDecoderFaacTm SubGhzProtocolDecoderFaacTm;

extern const SubGhzProtocolDecoder subghz_protocol_faac_tm_decoder;
extern const SubGhzProtocol subghz_protocol_faac_tm;

/* Encoder: externalized (see applications/main/subghz/protocols_ext/enc_faac_tm.c, loaded as a
 * "enc_faac_tm" SD plugin, 2026-12-12); get_string display: externalized the same way as
 * "decode_faac_tm". Core only keeps the decoder. */

void* subghz_protocol_decoder_faac_tm_alloc(SubGhzEnvironment* environment);
void subghz_protocol_decoder_faac_tm_free(void* context);
void subghz_protocol_decoder_faac_tm_reset(void* context);
void subghz_protocol_decoder_faac_tm_feed(void* context, bool level, uint32_t duration);
uint8_t subghz_protocol_decoder_faac_tm_get_hash_data(void* context);
SubGhzProtocolStatus subghz_protocol_decoder_faac_tm_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset);
SubGhzProtocolStatus
    subghz_protocol_decoder_faac_tm_deserialize(void* context, FlipperFormat* flipper_format);
void subghz_protocol_decoder_faac_tm_get_string(void* context, FuriString* output);

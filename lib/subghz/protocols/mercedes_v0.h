#pragma once

#include "base.h"
#include "../blocks/const.h"
#include "../blocks/decoder.h"
#include "../blocks/encoder.h"
#include "../blocks/generic.h"
#include "../blocks/math.h"
#include <lib/toolbox/manchester_decoder.h>

#define SUBGHZ_PROTOCOL_MERCEDES_V0_NAME "Mercedes V0"

typedef struct SubGhzProtocolDecoderMercedesV0 SubGhzProtocolDecoderMercedesV0;
typedef struct SubGhzProtocolEncoderMercedesV0 SubGhzProtocolEncoderMercedesV0;

extern const SubGhzProtocol subghz_protocol_mercedes_v0;

void* subghz_protocol_decoder_mercedes_v0_alloc(SubGhzEnvironment* environment);
void subghz_protocol_decoder_mercedes_v0_free(void* context);
void subghz_protocol_decoder_mercedes_v0_reset(void* context);
void subghz_protocol_decoder_mercedes_v0_feed(void* context, bool level, uint32_t duration);
uint8_t subghz_protocol_decoder_mercedes_v0_get_hash_data(void* context);
SubGhzProtocolStatus subghz_protocol_decoder_mercedes_v0_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset);
SubGhzProtocolStatus
    subghz_protocol_decoder_mercedes_v0_deserialize(void* context, FlipperFormat* flipper_format);
void subghz_protocol_decoder_mercedes_v0_get_string(void* context, FuriString* output);

void* subghz_protocol_encoder_mercedes_v0_alloc(SubGhzEnvironment* environment);
void subghz_protocol_encoder_mercedes_v0_free(void* context);
SubGhzProtocolStatus
    subghz_protocol_encoder_mercedes_v0_deserialize(void* context, FlipperFormat* flipper_format);
void subghz_protocol_encoder_mercedes_v0_stop(void* context);
LevelDuration subghz_protocol_encoder_mercedes_v0_yield(void* context);

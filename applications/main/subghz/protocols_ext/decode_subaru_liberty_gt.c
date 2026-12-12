/* decode_subaru_liberty_gt.fal : SD get_string for subaru_liberty_gt (ported from Fox FW). */
#include "subghz_decode_plugin_desc.h"
#include <lib/subghz/protocols/subaru_liberty_gt.h>
#include <lib/subghz/blocks/generic.h>

static void subaru_liberty_gt_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->generic) return;
    SubGhzBlockGeneric* generic = input->generic;
    furi_string_cat_printf(
        output,
        "%s %dbit\r\n"
        "Serial: 0x%08lX\r\n"
        "Key: 0x%08lX%08lX\r\n",
        generic->protocol_name,
        generic->data_count_bit,
        (unsigned long)generic->serial,
        (unsigned long)(generic->data >> 32),
        (unsigned long)(generic->data & 0xFFFFFFFF));
}

static const SubGhzDecodeEntry subaru_liberty_gt_items[] = {
    {.name = SUBGHZ_PROTOCOL_SUBARU_LIBERTY_GT_NAME, .get_string = subaru_liberty_gt_decode}};
static const SubGhzDecodeRegistry subaru_liberty_gt_registry = {
    .items = subaru_liberty_gt_items,
    .size = 1};
static const FlipperAppPluginDescriptor decode_subaru_liberty_gt_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &subaru_liberty_gt_registry};
const FlipperAppPluginDescriptor* decode_subaru_liberty_gt_ep(void) {
    return &decode_subaru_liberty_gt_descriptor;
}

#include "bbcvi.h"
BBCVI_EXPORT const BbcviPlugin *bbcvi_plugin_v1(void) {
    static const BbcviPlugin bad = {.size = sizeof(BbcviPlugin), .abi = 27};
    return &bad;
}

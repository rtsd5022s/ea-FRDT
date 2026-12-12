/* cli_main.c — tiny DLL-linked host executable for libeafrdt (pure C23). */
#include "c_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *reason_name(int r) {
    switch (r) {
        case EAFRDT_OVERFLOW: return "overflow";
        case EAFRDT_UNDERFLOW: return "underflow";
        case EAFRDT_TIMEOUT: return "timeout";
        case EAFRDT_IDENTITY: return "identity";
        case EAFRDT_NOT_A_NUMBER: return "nan";
        default: return "?";
    }
}

int main(int argc, char **argv) {
    printf("libeafrdt %s — DLL-linked host\n", eafrdt_version());
    if (argc < 2) {
        printf("usage: eafrdt-cli <format-id 0..16> [start] [multiplier] [timeout_sec]\n");
        return 0;
    }
    int fmt = atoi(argv[1]);
    double start = argc > 2 ? atof(argv[2]) : 1.0;
    double mult = argc > 3 ? atof(argv[3]) : 1.02;
    double timeout = argc > 4 ? atof(argv[4]) : 0.0;
    int reason = -1;
    long long steps = eafrdt_walk((enum eafrdt_fmt)fmt, start, mult, timeout, &reason);
    printf("format=%d start=%g mult=%g steps=%lld reason=%s\n", fmt, start, mult, steps, reason_name(reason));
    return 0;
}

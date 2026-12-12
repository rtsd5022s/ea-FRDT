/* consumer.c — minimal, self-contained example of using libeafrdt from plain C.
 *
 * Build with CMake (see examples/CMakeLists.txt) or by hand:
 *   clang -std=c23 -DEAFRDT_USE_DLL -I<prefix>/include consumer.c \
 *         -L<prefix>/lib -llibeafrdt -o consumer.exe
 * and put <prefix>/bin on PATH so consumer.exe finds libeafrdt.dll.
 */
#include "c_api.h"

#include <stdio.h>

int main(void) {
    printf("libeafrdt %s, %d formats\n", eafrdt_version(), eafrdt_format_count());
    printf("%-4s %-10s %-12s %s\n", "id", "token", "name", "bytes");
    for (int i = 0; i < eafrdt_format_count(); ++i) {
        enum eafrdt_fmt f = (enum eafrdt_fmt)i;
        printf("%-4d %-10s %-12s %d\n", i, eafrdt_format_token(f), eafrdt_format_name(f),
               eafrdt_format_bytes(f));
    }

    /* token/alias resolution round-trip */
    const char *aliases[] = {"f16", "fp8-e4m3", "decimal128", "dpd-dec64", "nope"};
    for (unsigned i = 0; i < sizeof(aliases) / sizeof(aliases[0]); ++i) {
        int id = eafrdt_format_by_token(aliases[i]);
        printf("token %-12s -> %d %s\n", aliases[i], id,
               id >= 0 ? eafrdt_format_name((enum eafrdt_fmt)id) : "(unknown)");
    }

    /* walk two contrasting formats: one binary, one decimal */
    const enum eafrdt_fmt probes[] = {EAFRDT_FP16, EAFRDT_BID128};
    for (unsigned i = 0; i < sizeof(probes) / sizeof(probes[0]); ++i) {
        int reason = -1;
        long long steps = eafrdt_walk(probes[i], 1.0, 1.02, 0.0, &reason);
        printf("walk %-8s steps=%-8lld reason=%d\n", eafrdt_format_token(probes[i]), steps,
               reason);
    }
    return 0;
}

/* test_capi.c — contract checks for the C ABI (baseline steps and reasons). */
#include "c_api.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

static void expect_steps(const char *label, enum eafrdt_fmt fmt, long long want, int want_reason) {
    int reason = -1;
    long long got = eafrdt_walk(fmt, 1.0, 1.02, 0.0, &reason);
    int ok = (got == want) && (reason == want_reason);
    printf("%-16s steps=%lld reason=%d  %s\n", label, got, reason, ok ? "OK" : "FAIL");
    if (!ok) ++failures;
}

int main(void) {
    printf("libeafrdt %s — C ABI self-check\n", eafrdt_version());
    expect_steps("fp4", EAFRDT_FP4, 16, EAFRDT_IDENTITY);
    expect_steps("fp6", EAFRDT_FP6, 16, EAFRDT_IDENTITY);
    expect_steps("fp8-e4m3", EAFRDT_FP8_E4M3, 16, EAFRDT_IDENTITY);
    expect_steps("fp8-e5m2", EAFRDT_FP8_E5M2, 16, EAFRDT_IDENTITY);
    expect_steps("f16", EAFRDT_FP16, 574, EAFRDT_OVERFLOW);
    expect_steps("bf16", EAFRDT_BF16, 3913, EAFRDT_OVERFLOW);
    expect_steps("tf32", EAFRDT_TF32, 4623, EAFRDT_OVERFLOW);
    expect_steps("f32", EAFRDT_F32, 4481, EAFRDT_OVERFLOW);
    expect_steps("f64", EAFRDT_F64, 35843, EAFRDT_OVERFLOW);
    expect_steps("x87", EAFRDT_X87, 573521, EAFRDT_OVERFLOW);
    expect_steps("fp128", EAFRDT_Q128, 573521, EAFRDT_OVERFLOW);
    expect_steps("dec32", EAFRDT_BID32, 11279, EAFRDT_OVERFLOW);
    expect_steps("dpd32", EAFRDT_DPD32, 11279, EAFRDT_OVERFLOW);
    expect_steps("dec64", EAFRDT_BID64, 44767, EAFRDT_OVERFLOW);
    expect_steps("dpd64", EAFRDT_DPD64, 44767, EAFRDT_OVERFLOW);
    expect_steps("dec128", EAFRDT_BID128, 714521, EAFRDT_OVERFLOW);
    expect_steps("dpd128", EAFRDT_DPD128, 714521, EAFRDT_OVERFLOW);
    printf("FAILS=%d\n", failures);
    return failures == 0 ? 0 : 1;
}

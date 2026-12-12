/* fw_internal.h — family-level engine entry points (not part of the public API). */
#ifndef FW_INTERNAL_H
#define FW_INTERNAL_H

#include "fw_fmt.h"

/* binary (FK_BIN) */
fw_val bin_from_double(const fw_fmt *f, double v);
fw_val bin_mul(const fw_fmt *f, fw_val a, fw_val b);
fw_val bin_ulp(const fw_fmt *f, fw_val a, int dir);
fw_val bin_factor(const fw_fmt *f, double factor);
int bin_is_inf(const fw_val *v);
int bin_is_nan(const fw_val *v);
int bin_is_zero(const fw_val *v);
int bin_equal(const fw_val *a, const fw_val *b);
double bin_to_double(const fw_fmt *f, const fw_val *v);
void bin_render(const fw_fmt *f, const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap);
void bin_bits(const fw_fmt *f, const fw_val *v, char *out, size_t cap);
int bin_pack(const fw_fmt *f, const fw_val *v, int packed, unsigned char *buf, int cap);

/* x87 (FK_X87) */
fw_val x87_from_double(double v);
fw_val x87_mul(fw_val a, fw_val b);
fw_val x87_ulp(fw_val a, int dir);
fw_val x87_factor(double factor);
int x87_is_inf(const fw_val *v);
int x87_is_nan(const fw_val *v);
int x87_is_zero(const fw_val *v);
int x87_equal(const fw_val *a, const fw_val *b);
double x87_to_double(const fw_val *v);
void x87_render(const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap);
void x87_bits(const fw_val *v, char *out, size_t cap);
int x87_pack(const fw_val *v, int packed, unsigned char *buf, int cap);

/* binary128 (FK_Q128) */
fw_val q128_from_double(double v);
fw_val q128_mul(fw_val a, fw_val b);
fw_val q128_ulp(fw_val a, int dir);
fw_val q128_factor(double factor);
int q128_is_inf(const fw_val *v);
int q128_is_nan(const fw_val *v);
int q128_is_zero(const fw_val *v);
int q128_equal(const fw_val *a, const fw_val *b);
double q128_to_double(const fw_val *v);
void q128_render(const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap);
void q128_bits(const fw_val *v, char *out, size_t cap);
int q128_pack(const fw_val *v, int packed, unsigned char *buf, int cap);

/* decimal BID dec32/dec64 (FK_DEC) */
fw_val dec_from_double(const fw_fmt *f, double v);
fw_val dec_mul(const fw_fmt *f, fw_val a, fw_val b);
fw_val dec_ulp(const fw_fmt *f, fw_val a, int dir);
fw_val dec_factor(const fw_fmt *f, double factor);
int dec_is_inf(const fw_val *v);
int dec_is_zero(const fw_val *v);
int dec_equal(const fw_val *a, const fw_val *b);
double dec_to_double(const fw_val *v);
void dec_render(const fw_fmt *f, const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap);
void dec_bits(const fw_fmt *f, const fw_val *v, char *out, size_t cap);
int dec_pack(const fw_fmt *f, const fw_val *v, unsigned char *buf, int cap);

/* decimal BID dec128 (FK_BIGDEC) */
fw_val bigdec_from_double(double v);
fw_val bigdec_mul(fw_val a, fw_val b);
fw_val bigdec_ulp(fw_val a, int dir);
fw_val bigdec_factor(double factor);
int bigdec_is_inf(const fw_val *v);
int bigdec_is_zero(const fw_val *v);
int bigdec_equal(const fw_val *a, const fw_val *b);
double bigdec_to_double(const fw_val *v);
void bigdec_render(const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap);
void bigdec_bits(const fw_val *v, char *out, size_t cap);
int bigdec_pack(const fw_val *v, unsigned char *buf, int cap);

/* DPD (FK_DPD) */
fw_val dpd_from_double(const fw_fmt *f, double v);
fw_val dpd_mul(const fw_fmt *f, fw_val a, double factor);
fw_val dpd_ulp(const fw_fmt *f, fw_val a, int dir);
int dpd_is_inf(const fw_val *v);
int dpd_is_zero(const fw_val *v);
int dpd_equal(const fw_val *a, const fw_val *b);
double dpd_to_double(const fw_val *v);
void dpd_render(const fw_fmt *f, const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap);
void dpd_bits(const fw_fmt *f, const fw_val *v, char *out, size_t cap);
int dpd_pack(const fw_fmt *f, const fw_val *v, unsigned char *buf, int cap);
unsigned dpd_encode3(unsigned d2, unsigned d1, unsigned d0);
void dpd_decode3(unsigned code, unsigned *d2, unsigned *d1, unsigned *d0);

/* misc shared */
int fw_bits_pack_bytes(const char *bits, unsigned char *buf, int cap);
void fw_factor_digits(double factor, char *num, char *den, int *num_digits, int *den_digits);
void fw_render_decimal(const char *sign, const char *coeff, int exp10, int ndigits,
                       fw_disp_fmt df, int digits, char *out, size_t cap);

#endif /* FW_INTERNAL_H */

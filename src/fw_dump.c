/* fw_dump.c — v2 dump: 256-byte fixed header, then raw little/big-endian records. */
#include "fw_dump.h"
#include "fw_str.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <io.h>
#endif

static uint32_t g_crc_table[256];
static bool g_crc_ready = false;

static void crc_init(void) {
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        g_crc_table[i] = c;
    }
    g_crc_ready = true;
}

static uint32_t crc_update(uint32_t crc, const unsigned char *p, size_t n) {
    if (!g_crc_ready) crc_init();
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) crc = g_crc_table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

int fw_dump_record_width(const fw_fmt *f) {
    if (f->id == 6 && g_dump_packed_active) return 3; /* tf32 tight 19-bit record */
    return f->bytes;
}

void fw_dump_begin(const fw_fmt *f, int step_mode, int start_kind, double start_value,
                   double factor, int timeout_s, int loop, double delay_ms) {
    if (!g_dump_file) return;
    g_dump_format_id = f->id;
    g_dump_packed_active = (g_dump_packed && f->id == 6) ? 1 : 0; /* only tf32 has a tight form */
    g_dump_step_mode = step_mode;
    g_dump_start_kind = start_kind;
    g_dump_start_value = start_value;
    g_dump_factor = factor;
    g_dump_record_size = fw_dump_record_width(f);
    g_dump_bytes_written = 0;
    snprintf(g_fmt_name, sizeof(g_fmt_name), "%s", f->tok);
    if (!g_dump_raw) fseek(g_dump_file, 256, SEEK_SET);
    (void)timeout_s;
    (void)loop;
    (void)delay_ms;
}

void fw_dump_record(const fw_fmt *f, const fw_val *v) {
    if (!g_dump_file || !g_dump_records_enabled) return;
    unsigned char buf[32];
    int n = fw_val_pack(f, v, g_dump_packed_active, buf, (int)sizeof(buf));
    if (n <= 0) return;
    fwrite(buf, 1, (size_t)n, g_dump_file);
    g_dump_bytes_written += n;
}

void fw_dump_finish(void) {
    if (!g_dump_file) return;
    fflush(g_dump_file);
    if (g_dump_raw) {
        fclose(g_dump_file);
        g_dump_file = NULL;
        return;
    }
    long payload_n = g_dump_bytes_written;
    uint32_t payload_crc = 0;
    if (payload_n > 0) {
        fseek(g_dump_file, 256, SEEK_SET);
        unsigned char chunk[8192];
        size_t got;
        while ((got = fread(chunk, 1, sizeof(chunk), g_dump_file)) > 0)
            payload_crc = crc_update(payload_crc, chunk, got);
    }
    unsigned char hdr[256];
    memset(hdr, 0, sizeof(hdr));
    memcpy(hdr + 0x00, "EAFRDT2", 7);
    hdr[0x08] = 2;
    hdr[0x0A] = (unsigned char)g_dump_endian;
    hdr[0x0B] = (unsigned char)g_dump_packed_active;
    if (payload_n == 0) {
        uint32_t flags = 1u << 2;
        memcpy(hdr + 0x0C, &flags, 4);
    }
    memcpy(hdr + 0x14, &payload_crc, 4);
    uint64_t payload_bytes = (uint64_t)payload_n;
    memcpy(hdr + 0x18, &payload_bytes, 8);
    uint32_t rsize = (uint32_t)g_dump_record_size;
    uint64_t record_count = rsize > 0 ? (uint64_t)(payload_n / (long)rsize) : 0ull;
    memcpy(hdr + 0x20, &record_count, 8);
    memcpy(hdr + 0x28, &rsize, 4);
    hdr[0x2C] = (unsigned char)g_dump_format_id;
    hdr[0x2D] = (unsigned char)g_dump_step_mode;
    hdr[0x2E] = (unsigned char)g_dump_start_kind;
    hdr[0x2F] = (unsigned char)(g_result.reason >= 0 ? g_result.reason : 0xFF);
    memcpy(hdr + 0x30, &g_dump_start_value, 8);
    memcpy(hdr + 0x38, &g_dump_factor, 8);
    int64_t ts = (int64_t)time(NULL);
    memcpy(hdr + 0x40, &ts, 8);
    uint64_t elapsed_us = (uint64_t)(g_result.elapsed_ms * 1000.0);
    memcpy(hdr + 0x48, &elapsed_us, 8);
    uint32_t timeout_s = (uint32_t)g_timeout_sec;
    memcpy(hdr + 0x50, &timeout_s, 4);
    int32_t loop = g_json_loop;
    memcpy(hdr + 0x54, &loop, 4);
    double delay_ms = g_json_delay_ms;
    memcpy(hdr + 0x58, &delay_ms, 8);
    size_t nc = strlen(g_fmt_name);
    if (nc > 31) nc = 31;
    memcpy(hdr + 0x60, g_fmt_name, nc);
    const char *ver = "v" FW_VERSION;
    memcpy(hdr + 0x80, ver, strlen(ver));
    uint32_t header_crc = crc_update(0, hdr, 256);
    memcpy(hdr + 0x10, &header_crc, 4);

    fflush(g_dump_file);
    fseek(g_dump_file, 0, SEEK_SET);
    fwrite(hdr, 1, 256, g_dump_file);
    fflush(g_dump_file);
#ifdef _WIN32
    _chsize_s(_fileno(g_dump_file), 256 + (long long)payload_n);
#endif
    fclose(g_dump_file);
    g_dump_file = NULL;
}

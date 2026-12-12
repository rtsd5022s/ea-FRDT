/* fw_dump.h — v2 dump writer (256-byte header + raw records). */
#ifndef FW_DUMP_H
#define FW_DUMP_H

#include "fw_fmt.h"

void fw_dump_begin(const fw_fmt *f, int step_mode, int start_kind, double start_value,
                   double factor, int timeout_s, int loop, double delay_ms);
void fw_dump_record(const fw_fmt *f, const fw_val *v);
void fw_dump_finish(void);
int fw_dump_record_width(const fw_fmt *f);

#endif /* FW_DUMP_H */

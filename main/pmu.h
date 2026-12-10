#pragma once

#include <stdbool.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* AXP2101 电源管理：读板载电池电量/充电状态，更新状态栏；PCF85063ATL 硬件 RTC */
void pmu_start(void);
void pmu_set_low_power(bool low_power);
bool rtc_read_time(struct tm *out);
bool rtc_write_time(const struct tm *in);

#ifdef __cplusplus
}
#endif

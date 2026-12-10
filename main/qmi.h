#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* QMI8658 六轴 IMU：按重力方向自动旋转屏幕（四象限） */
void qmi_start(lv_display_t *disp);
void qmi_set_low_power(bool low_power);

#ifdef __cplusplus
}
#endif

/* LVGL config for the host simulator only (the board uses the code example's
 * lv_conf.h with the extra fonts enabled, see firmware/README.md). */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH          32
#define LV_USE_OS               LV_OS_NONE
#define LV_MEM_SIZE             (2U * 1024U * 1024U)
#define LV_USE_LOG              0
#define LV_USE_ASSERT_NULL      1
#define LV_USE_ASSERT_MALLOC    1

#define LV_FONT_MONTSERRAT_14   1
#define LV_FONT_MONTSERRAT_16   1
#define LV_FONT_MONTSERRAT_22   1
#define LV_FONT_MONTSERRAT_24   1
#define LV_FONT_MONTSERRAT_28   1
#define LV_FONT_MONTSERRAT_48   1
#define LV_FONT_DEFAULT         &lv_font_montserrat_14

#endif

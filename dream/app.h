/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: dreamwave / chillwave / synthwave firmware for the M-VAVE FM-1. Built on fm1-base (MPL-2.0).
 * This header is the app's half of the contract with the platform (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "D.R.E.A.M.S"
#define APP_SPLASH_RGB RGB(255, 46, 151)
#define APP_SPLASH                       /* our own boot screen: the night sky the intro starts from */
void app_splash(void);
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */

/* the store: the app's settings, the panel calibration (the platform's) and Bluetooth's slot (kept for later layers) */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_BLE, OBJ_SONG0, OBJ_SONG1, OBJ_SONG2, OBJ_SONG3, OBJ_SONG4, OBJ_SONG5, OBJ_SONG6,
       OBJ_SONG7, OBJ_NOBJ };
/* eight songs, 8 KiB each (an A/B pair of sectors) */
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u, 0xDA000u, 0xD8000u, 0xD6000u, 0xD4000u, 0xD2000u, 0xD0000u, \
                       0xCE000u, 0xCC000u}
#define FM1B_ERASE_SLICED 1             /* a save's erase in 1 ms windows: the sound plays on */

/* the contract: the platform calls these */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* the host simulator's checks (host/plat_host.c "expect"): stage, boots, saved, voices */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);

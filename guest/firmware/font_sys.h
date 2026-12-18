/* EncoreOS firmware: proportional UI font (generated font_sys.c).
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#define SYS_FONT_MAX_H 20
struct sys_glyph { uint8_t width; uint32_t rows[SYS_FONT_MAX_H]; };
struct sys_font { uint8_t height, ascent; struct sys_glyph g[95]; };
extern const struct sys_font font_regular, font_bold;

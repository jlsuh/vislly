#ifndef BARCODE_H_
#define BARCODE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "graphics.h"

#ifdef __wasm__
#define WASM_EXPORT(name) __attribute__((export_name(name)))
#else
#define WASM_EXPORT(name)
#endif

#define ASCII_LOWERCASED_A 'a'
#define ASCII_LOWERCASED_Z 'z'
#define ASCII_MAX_CONTROL_CHAR 31
#define ASCII_NINE '9'
#define ASCII_UPPERCASED_A 'A'
#define ASCII_UPPERCASED_Z 'Z'
#define ASCII_ZERO '0'
#define BAR '1'
#define DIGITS_COUNT 10
#define NULL_TERMINATOR '\0'

#define MAX_WIDTH 13000
#define MAX_HEIGHT 1200

#define BASE_BAR_HEIGHT_PX 160
#define BASE_MODULE_WIDTH_PX 4
#define BASE_VERTICAL_QUIET_ZONE_PX 30
#define HORIZONTAL_QUIET_ZONE_MULTIPLIER 10

#define BARCODE_BUFFER_SIZE 8192
#define DATA_BUFFER_SIZE 32768

#define MAX_DPR 4
#define MIN_DPR 1

#define SYMBOL_FONT_SIZE 46
#define SYMBOL_TEXT_BOUNDING_HEIGHT 32
#define SYMBOL_TEXT_PADDING_TOP_Y 2

#define CUSTOM_FONT_GLYPH_COUNT 95
#define CUSTOM_FONT_GLYPH_SIZE 64

#define MATH_MAX(a, b) ((a) > (b) ? (a) : (b))
#define MATH_MIN(a, b) ((a) < (b) ? (a) : (b))
#define MATH_ABS(x) ((x) < 0 ? -(x) : (x))

extern char data_buffer[DATA_BUFFER_SIZE];
extern int canvas_height;
extern int canvas_width;
extern int dpr;
extern int symbol_buffer[BARCODE_BUFFER_SIZE];
extern uint32_t pixels[MAX_WIDTH * MAX_HEIGHT];

extern uint8_t custom_font_glyphs[CUSTOM_FONT_GLYPH_COUNT * CUSTOM_FONT_GLYPH_SIZE * CUSTOM_FONT_GLYPH_SIZE];
extern uint8_t custom_font_widths[CUSTOM_FONT_GLYPH_COUNT];

bool is_control_char(char c);
bool is_digit(char c);
bool is_lowercased_alpha(char c);
bool is_uppercased_alpha(char c);
bool wasm_strncmp(const char *s1, const char *s2, int n);
char digit_to_char(int d);
int char_to_digit(char c);
int draw_pattern(Canvas *c, const char *const pattern, int x, int y, int module_width, int bar_height);
int mod10_complement(const char *const data_buffer, size_t len, int odd_pos_weight, int even_pos_weight,
                     int checksum_modulo);
int wasm_strlen(const char *s);
void *wasm_memset(void *dest, int c, size_t n);

char *get_data_buffer(void);
int get_data_buffer_size(void);
int get_height(void);
int get_width(void);
uint32_t *get_pixel_buffer(void);
void set_dpr(int user_dpr);

uint8_t *get_custom_font_widths_buffer(void);
uint8_t *get_custom_font_glyphs_buffer(void);

int measure_text(const char *text);
void draw_text(Canvas *c, const char *text, int x, int y);
void draw_centered_text(Canvas *c, const char *text, int bounding_x, int bounding_width, int y);

WASM_EXPORT("get_data_buffer") char *get_data_buffer(void);
WASM_EXPORT("get_data_buffer_size") int get_data_buffer_size(void);
WASM_EXPORT("get_height") int get_height(void);
WASM_EXPORT("get_pixel_buffer") uint32_t *get_pixel_buffer(void);
WASM_EXPORT("get_width") int get_width(void);
WASM_EXPORT("set_dpr") void set_dpr(int user_dpr);

WASM_EXPORT("get_custom_font_widths_buffer") uint8_t *get_custom_font_widths_buffer(void);
WASM_EXPORT("get_custom_font_glyphs_buffer") uint8_t *get_custom_font_glyphs_buffer(void);

WASM_EXPORT("render") extern void render(void);

#endif // BARCODE_H_

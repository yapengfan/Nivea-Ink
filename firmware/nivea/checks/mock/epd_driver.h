#pragma once
#include <stdint.h>
#define EPD_WIDTH 960
#define EPD_HEIGHT 540
struct Rect {int w,h;};
struct Rect_t {int x,y,w,h;};
enum DrawMode_t { BLACK_ON_WHITE = 1, WHITE_ON_BLACK = 4 };
bool epd_pipeline_ready();
void epd_init();void epd_poweron();void epd_clear();void epd_poweroff();
Rect epd_full_screen();
void epd_draw_grayscale_image(Rect,uint8_t*);
void epd_draw_frame_1bit(Rect_t,uint8_t*,DrawMode_t,int32_t);

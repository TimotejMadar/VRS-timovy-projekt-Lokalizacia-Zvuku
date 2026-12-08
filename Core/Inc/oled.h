#ifndef OLED_H
#define OLED_H

#include "main.h"

#define OLED_ADDR    0x3C   /* 7-bit adresa, niektore moduly 0x3D */
#define OLED_WIDTH   128
#define OLED_HEIGHT  64

uint8_t OLED_Init(void);    /* 0 = OK, 1 = displej neodpoveda */
void    OLED_Clear(void);
void    OLED_DrawXBM(int x0, int y0, const unsigned char *bits,
                     int w, int h, uint8_t invert);
void    OLED_Update(void);

#endif

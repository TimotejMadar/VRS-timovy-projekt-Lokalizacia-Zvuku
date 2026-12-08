/*
 * oled.c
 *
 *  Created on: 26. 11. 2026
 *      Author: tomsl
 */


#include "oled.h"
#include <string.h>

#define TIMEOUT 100000UL

static uint8_t fb[OLED_WIDTH * OLED_HEIGHT / 8];   /* obraz v RAM, 1024 B */

/* cakanie na priznak s timeoutom */
static uint8_t wait_flag(uint32_t (*flag)(const I2C_TypeDef *))
{
    uint32_t t = TIMEOUT;
    while (!flag(I2C1)) {
        if (LL_I2C_IsActiveFlag_NACK(I2C1) || --t == 0) return 1;
    }
    return 0;
}

/* posle: START, adresa, riadiaci bajt, data, STOP (len max 254) */
static uint8_t oled_write(uint8_t control, const uint8_t *data, uint8_t len)
{
    uint32_t t = TIMEOUT;
    while (LL_I2C_IsActiveFlag_BUSY(I2C1)) {
        if (--t == 0) return 1;
    }

    LL_I2C_HandleTransfer(I2C1, OLED_ADDR << 1, LL_I2C_ADDRSLAVE_7BIT, len + 1,
                          LL_I2C_MODE_AUTOEND, LL_I2C_GENERATE_START_WRITE);

    if (wait_flag(LL_I2C_IsActiveFlag_TXIS)) goto error;
    LL_I2C_TransmitData8(I2C1, control);

    for (uint8_t i = 0; i < len; i++) {
        if (wait_flag(LL_I2C_IsActiveFlag_TXIS)) goto error;
        LL_I2C_TransmitData8(I2C1, data[i]);
    }

    if (wait_flag(LL_I2C_IsActiveFlag_STOP)) goto error;
    LL_I2C_ClearFlag_STOP(I2C1);
    return 0;

error:
    LL_I2C_ClearFlag_NACK(I2C1);
    LL_I2C_ClearFlag_STOP(I2C1);
    return 1;
}

static uint8_t oled_cmd(uint8_t cmd)
{
    return oled_write(0x00, &cmd, 1);
}

uint8_t OLED_Init(void)
{
    static const uint8_t init[] = {
        0xAE,             /* display OFF */
        0xD5, 0x80,       /* hodiny */
        0xA8, 0x3F,       /* 64 riadkov */
        0xD3, 0x00,       /* bez posunu */
        0x40,             /* start line 0 */
        0x8D, 0x14,       /* charge pump ON */
        0x20, 0x02,       /* page adresovanie */
        0xA1, 0xC8,       /* orientacia */
        0xDA, 0x12,       /* COM piny */
        0x81, 0xCF,       /* kontrast */
        0xD9, 0xF1,
        0xDB, 0x40,
        0xA4, 0xA6,       /* zobrazuj RAM, neinvertovane */
        0xAF              /* display ON */
    };

    LL_mDelay(100);       /* displej potrebuje po zapnuti chvilu */

    for (uint32_t i = 0; i < sizeof(init); i++) {
        if (oled_cmd(init[i])) return 1;
    }

    OLED_Clear();
    OLED_Update();
    return 0;
}

void OLED_Clear(void)
{
    memset(fb, 0, sizeof(fb));
}

/* XBM: riadky zlava doprava, najnizsi bit = lavy pixel */
void OLED_DrawXBM(int x0, int y0, const unsigned char *bits,
                  int w, int h, uint8_t invert)
{
    int bytes_per_row = (w + 7) / 8;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int px = x0 + x, py = y0 + y;
            if (px < 0 || px >= OLED_WIDTH || py < 0 || py >= OLED_HEIGHT) continue;

            uint8_t on = (bits[y * bytes_per_row + x / 8] >> (x % 8)) & 1;
            if (invert) on ^= 1;

            if (on) fb[px + (py / 8) * OLED_WIDTH] |=  (1 << (py % 8));
            else    fb[px + (py / 8) * OLED_WIDTH] &= ~(1 << (py % 8));
        }
    }
}

void OLED_Update(void)
{
    for (uint8_t page = 0; page < OLED_HEIGHT / 8; page++) {
        oled_cmd(0xB0 + page);    /* cislo stranky */
        oled_cmd(0x00);           /* stlpec - dolne 4 bity */
        oled_cmd(0x10);           /* stlpec - horne 4 bity */
        oled_write(0x40, &fb[page * OLED_WIDTH], OLED_WIDTH);
    }
}

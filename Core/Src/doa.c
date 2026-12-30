/**
 ******************************************************************************
 * @file    doa.c
 * @brief   Odhad smeru zvuku zo 4 mikrofónov (krížová korelácia + TDOA)
 *
 * FYZIKA
 * Zvuk z diaľky dorazí k mikrofónom ako rovinná vlna. Mikrofón bližšie k zdroju
 * ho zachytí skôr. Rozdiel príchodu medzi mikrofónmi i a j (TDOA, tau_ij) závisí
 * len od smeru zdroja u a od vzájomnej polohy:
 *
 *        tau_ij = t_i - t_j = (r_j - r_i) . u / c
 *
 * kde r sú polohy mikrofónov, u jednotkový vektor smerom k zdroju a c rýchlosť
 * zvuku. Každá dvojica dáva jednu rovnicu pre dve neznáme (zložky u). Máme dve
 * dvojice (uhlopriečky), teda 2 rovnice pre 2 neznáme. Výsledok je 2D vektor,
 * preto rozlíšime zvuk spredu aj zozadu (dva mikrofóny by dali len -90..+90).
 *
 * Konvencia uhla: 0 = hore (os +y), 90 = doprava (os +x), rastie v smere
 * hodinových ručičiek ako na kompase.
 ******************************************************************************
 */
#include "doa.h"

#include <math.h>
#include <string.h>


/* Polohy mikrofónov [x, y] v metroch, počiatok v strede štvorca.
 * M1..M4 idú v smere hodinových ručičiek od pravého horného rohu. */
static const float k_mic_pos[DOA_NUM_MICS][2] =
{
  { +DOA_HALF_SIDE_M, +DOA_HALF_SIDE_M },   /* M1: vpravo hore */
  { +DOA_HALF_SIDE_M, -DOA_HALF_SIDE_M },   /* M2: vpravo dole */
  { -DOA_HALF_SIDE_M, -DOA_HALF_SIDE_M },   /* M3: vľavo dole  */
  { -DOA_HALF_SIDE_M, +DOA_HALF_SIDE_M }    /* M4: vľavo hore  */
};

/* Použité dvojice mikrofónov (indexy od 0): uhlopriečky (M1,M3) a (M2,M4) */
static const uint8_t k_pair[DOA_NUM_PAIRS][2] =
{
  {0, 2}, {1, 3}
};

/* ---------------------------------------------------------------------------
 * Inicializácia: všetko, čo závisí len od geometrie, spočítame jedenkrát.
 * ------------------------------------------------------------------------ */
void doa_init(doa_t *d)
{
  memset(d, 0, sizeof(*d));

  float ata00 = 0.0f, ata01 = 0.0f, ata11 = 0.0f;

  for (uint8_t p = 0; p < DOA_NUM_PAIRS; p++)
  {
    const uint8_t i = k_pair[p][0];
    const uint8_t j = k_pair[p][1];

    /* a = r_j - r_i  (riadok matice A v rovnici tau = A . (u / c)) */
    const float ax = k_mic_pos[j][0] - k_mic_pos[i][0];
    const float ay = k_mic_pos[j][1] - k_mic_pos[i][1];
    d->pair_vec[p][0] = ax;
    d->pair_vec[p][1] = ay;

    ata00 += ax * ax;
    ata01 += ax * ay;
    ata11 += ay * ay;

    /* Zvuk sa medzi dvoma mikrofónmi nemôže oneskoriť o viac než vzdialenosť / c.
     * Hľadáme preto maximum korelácie len vo fyzikálne možnom okne (+2 vzorky
     * rezerva). Menej lagov = menej výpočtov a menej falošných maxím. */
    const float dist = sqrtf(ax * ax + ay * ay);
    int lag = (int)ceilf(dist * DOA_SAMPLE_RATE_HZ / DOA_SPEED_OF_SOUND) + 2;
    if (lag > DOA_MAX_LAG) { lag = DOA_MAX_LAG; }
    d->lag_max[p] = (int16_t)lag;
  }

  /* Metóda najmenších štvorcov: v = (A^T A)^-1 . A^T . tau.
   * Matica (A^T A) je len 2x2, jej inverziu spočítame raz tu. */
  const float det = ata00 * ata11 - ata01 * ata01;
  d->inv_ata[0][0] =  ata11 / det;
  d->inv_ata[0][1] = -ata01 / det;
  d->inv_ata[1][0] = -ata01 / det;
  d->inv_ata[1][1] =  ata00 / det;

  d->result.status = DOA_STATUS_COLLECTING;
}

void doa_process_block(doa_t *d, const int16_t m[DOA_NUM_MICS][DOA_BLOCK_LEN])
{
  /* Spracovanie pribudne v nasledujúcich krokoch. */
  (void)d;
  (void)m;
}

const doa_result_t *doa_get_result(const doa_t *d)
{
  return &d->result;
}

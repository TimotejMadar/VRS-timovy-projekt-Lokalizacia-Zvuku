/**
 ******************************************************************************
 * @file    doa.c
 * @brief   Odhad smeru zvuku zo 4 mikrofónov (krížová korelácia + TDOA)
 *
 * FYZIKA V KOSTKE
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

#include <float.h>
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

#define PI_F  3.14159265358979f

static float wrap_360(float a)
{
  while (a < 0.0f)    { a += 360.0f; }
  while (a >= 360.0f) { a -= 360.0f; }
  return a;
}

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

static void reset_accumulators(doa_t *d)
{
  memset(d->corr, 0, sizeof(d->corr));
  memset(d->energy, 0, sizeof(d->energy));
  d->active_blocks = 0;
}

/* Normalizovaná korelácia pre dvojicu p a oneskorenie k.
 * Pre väčšie |k| sa v bloku prekrýva menej vzoriek (N - |k|), preto delíme ich
 * počtom - inak by korelácia umelo klesala s |k| a maximum by sa ťahalo k nule. */
static float lag_value(const doa_t *d, uint8_t p, int k)
{
  const int overlap = (int)DOA_BLOCK_LEN - ((k < 0) ? -k : k);
  return d->corr[p][k + DOA_MAX_LAG] / ((float)d->active_blocks * (float)overlap);
}

/* ---------------------------------------------------------------------------
 * Odhad po nazbieraní DOA_BLOCKS_PER_ESTIMATE blokov: TDOA a uhol (bez vyhladenia).
 * ------------------------------------------------------------------------ */
static int doa_estimate(doa_t *d)
{
  float tau[DOA_NUM_PAIRS];

  for (uint8_t p = 0; p < DOA_NUM_PAIRS; p++)
  {
    const int L = d->lag_max[p];

    /* 1) Hrubé maximum korelácie = celé vzorky oneskorenia */
    int   k_best = 0;
    float y_best = -FLT_MAX;
    for (int k = -L; k <= L; k++)
    {
      const float y = lag_value(d, p, k);
      if (y > y_best) { y_best = y; k_best = k; }
    }

    /* 2) Parabolická interpolácia: cez maximum a jeho dvoch susedov preložíme
     *    parabolu a nájdeme jej vrchol. Takto dostaneme oneskorenie aj na
     *    zlomky vzorky. Vzorka je pri 100 kHz 10 us = 3,4 mm dráhy zvuku, čo je
     *    pri 10 cm základni hrubé rozlíšenie; interpolácia ho výrazne zlepší. */
    float delta = 0.0f;
    if ((k_best > -L) && (k_best < L))
    {
      const float ym = lag_value(d, p, k_best - 1);
      const float yp = lag_value(d, p, k_best + 1);
      const float den = ym - 2.0f * y_best + yp;
      if (den < 0.0f) { delta = 0.5f * (ym - yp) / den; }
    }

    /* R_ij[k] = sum x_i[n] * x_j[n+k]: maximum pri k znamená, že j dostalo
     * signál o k vzoriek NESKÔR než i, teda tau_ij = t_i - t_j = -k / fs. */
    tau[p] = -((float)k_best + delta) / DOA_SAMPLE_RATE_HZ;
    d->tdoa_s[p] = tau[p];
  }

  /* 3) Najmenšie štvorce: v = (A^T A)^-1 . A^T . tau, kde v = u / c */
  float b0 = 0.0f, b1 = 0.0f;
  for (uint8_t p = 0; p < DOA_NUM_PAIRS; p++)
  {
    b0 += d->pair_vec[p][0] * tau[p];
    b1 += d->pair_vec[p][1] * tau[p];
  }
  const float vx = d->inv_ata[0][0] * b0 + d->inv_ata[0][1] * b1;
  const float vy = d->inv_ata[1][0] * b0 + d->inv_ata[1][1] * b1;

  /* Kontrola konzistencie: |v| * c má byť približne 1 (u je jednotkový vektor).
   * Ak nie, namerané TDOA si protirečia (odraz, rušenie, viac zdrojov). */
  const float norm = sqrtf(vx * vx + vy * vy);
  const float speed_ratio = norm * DOA_SPEED_OF_SOUND;
  if ((speed_ratio < DOA_SPEED_NORM_MIN) || (speed_ratio > DOA_SPEED_NORM_MAX))
  {
    return 0;
  }

  /* 4) Uhol: vx ~ sin(theta), vy ~ cos(theta)  ->  theta = atan2(vx, vy) */
  d->result.angle_raw_deg = wrap_360(atan2f(vx, vy) * 180.0f / PI_F);
  d->result.angle_deg = d->result.angle_raw_deg;
  return 1;
}

/* ---------------------------------------------------------------------------
 * Spracovanie jedného bloku (d->x je už bez DC zložky)
 * ------------------------------------------------------------------------ */
static void process_block(doa_t *d)
{
  /* int64, aby sa nič nepretieklo: 256 * (4095^2) by pre int32 už bolo na hrane */
  int64_t e[DOA_NUM_MICS];
  int64_t e_total = 0;

  for (uint8_t m = 0; m < DOA_NUM_MICS; m++)
  {
    int64_t s = 0;
    for (uint32_t n = 0; n < DOA_BLOCK_LEN; n++)
    {
      s += (int32_t)d->x[m][n] * (int32_t)d->x[m][n];
    }
    e[m] = s;
    e_total += s;
  }

  /* 2) Detekcia ticha: RMS všetkých mikrofónov. Bez nej by sme počítali smer
   *    z čistého šumu a displej by "skákal" náhodnými uhlami. */
  const float mean_power = (float)e_total / (float)(DOA_NUM_MICS * DOA_BLOCK_LEN);
  d->result.level_rms = sqrtf(mean_power);

  if (d->result.level_rms < DOA_SILENCE_RMS)
  {
    d->silent_run++;
    if (d->silent_run >= DOA_BLOCKS_PER_ESTIMATE)
    {
      /* dlhšie ticho: zabudni rozpracované aj históriu, nový zvuk začne odznova */
      reset_accumulators(d);
      d->hist_count = 0;
      d->hist_idx = 0;
      d->silent_run = DOA_BLOCKS_PER_ESTIMATE;
      d->result.status = DOA_STATUS_SILENCE;
    }
    return;
  }
  d->silent_run = 0;

  /* 3) Krížová korelácia pre obe uhlopriečky.
   *    R_ij[k] = sum_n x_i[n] * x_j[n+k]  pre k = -L .. +L.
   *    Keď sú signály rovnaké, ale j je oneskorené o k vzoriek, je v R_ij[k]
   *    ostré maximum: tam sa "zhodujú". Tak zmeriame časový rozdiel. */
  for (uint8_t p = 0; p < DOA_NUM_PAIRS; p++)
  {
    const int16_t *xi = d->x[k_pair[p][0]];
    const int16_t *xj = d->x[k_pair[p][1]];
    const int L = d->lag_max[p];

    for (int k = -L; k <= L; k++)
    {
      const int n0 = (k < 0) ? -k : 0;
      const int n1 = (k < 0) ? (int)DOA_BLOCK_LEN : ((int)DOA_BLOCK_LEN - k);
      int64_t s = 0;
      for (int n = n0; n < n1; n++)
      {
        s += (int32_t)xi[n] * (int32_t)xj[n + k];
      }
      /* Sčítavanie korelácií cez 8 blokov: signál sa sčíta "koherentne" (rastie
       * lineárne), nekorelovaný šum len odmocninou, takže pomer signál/šum sa zlepší. */
      d->corr[p][k + DOA_MAX_LAG] += (float)s;
    }
  }
  for (uint8_t m = 0; m < DOA_NUM_MICS; m++)
  {
    d->energy[m] += (float)e[m];
  }
  d->active_blocks++;

  if (d->active_blocks >= DOA_BLOCKS_PER_ESTIMATE)
  {
    d->result.status = doa_estimate(d) ? DOA_STATUS_OK : DOA_STATUS_LOW_QUALITY;
    reset_accumulators(d);
  }
  else if (d->result.status == DOA_STATUS_SILENCE)
  {
    d->result.status = DOA_STATUS_COLLECTING;
  }
}

/* Odčítanie DC zložky: MAX4466 má výstup posunutý do stredu napájania (~2048 LSB).
 * Korelácia by bez odčítania dominovala konštantou (DC x DC), nie signálom. */
static void remove_dc(doa_t *d)
{
  for (uint8_t m = 0; m < DOA_NUM_MICS; m++)
  {
    int32_t sum = 0;
    for (uint32_t n = 0; n < DOA_BLOCK_LEN; n++) { sum += d->x[m][n]; }
    const int16_t mean = (int16_t)(sum / (int32_t)DOA_BLOCK_LEN);
    for (uint32_t n = 0; n < DOA_BLOCK_LEN; n++) { d->x[m][n] = (int16_t)(d->x[m][n] - mean); }
  }
}

static int skip_this_block(doa_t *d)
{
  const uint32_t c = d->block_counter++;
  return (c % DOA_PROCESS_EVERY_NTH) != 0U;
}

void doa_process_block(doa_t *d, const int16_t m[DOA_NUM_MICS][DOA_BLOCK_LEN])
{
  if (skip_this_block(d)) { return; }

  /* Blok hneď skopírujeme: pôvodné dáta (DMA buffer) môžu byť čoskoro prepísané
   * a DC zložku odstraňujeme v kópii, nie vo vstupe. */
  for (uint8_t i = 0; i < DOA_NUM_MICS; i++)
  {
    memcpy(d->x[i], m[i], sizeof(d->x[i]));
  }
  remove_dc(d);
  process_block(d);
}

const doa_result_t *doa_get_result(const doa_t *d)
{
  return &d->result;
}

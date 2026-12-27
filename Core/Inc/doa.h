/**
 ******************************************************************************
 *
 * Modul nepozná HAL ani konkrétnu perifériu MCU. Dostane bloky vzoriek
 * int16_t m[4][256] a vráti uhol 0..360 stupňov (a polohu 1..24). Vďaka tomu
 * ho možno otestovať na PC (pozri Tests/doa/host_sim.c) bez hardvéru.
 *
 * Mikrofóny sú očíslované M1..M4 v smere hodinových ručičiek, začína sa
 * v pravom hornom rohu štvorca a končí v ľavom hornom:
 *
 *        M4 ------- M1          0 stupňov = hore (dopredu)
 *        |           |          uhol rastie v smere hodinových ručičiek
 *        M3 ------- M2
 *
 * Používajú sa len uhlopriečky: dvojice (M1,M3) a (M2,M4).
 ******************************************************************************
 */
#ifndef DOA_H_
#define DOA_H_

#include <stdint.h>

/* ---------------------------------------------------------------------------
 * Parametre systému (podľa README projektu)
 * ------------------------------------------------------------------------ */
#define DOA_NUM_MICS             4
#define DOA_NUM_PAIRS            2          /* uhlopriečky (M1,M3) a (M2,M4) */
#define DOA_BLOCK_LEN            256U       /* vzoriek na mikrofón v jednom bloku */
#define DOA_BLOCKS_PER_ESTIMATE  8U         /* koľko blokov sa sčíta pred jedným odhadom */
#define DOA_MAX_LAG              44         /* k = -44 .. +44 vzoriek */
#define DOA_NUM_LAGS             (2 * DOA_MAX_LAG + 1)
#define DOA_SMOOTH_COUNT         5U         /* počet odhadov v kĺzavom priemere */

#define DOA_SAMPLE_RATE_HZ       100000.0f  /* vzorkovanie jedného mikrofónu */
#define DOA_SPEED_OF_SOUND       343.0f     /* [m/s] pri ~20 stupňoch C */
#define DOA_HALF_SIDE_M          0.05f      /* polovica strany štvorca (strana 10 cm) */

/* Zo všetkých prichádzajúcich blokov sa spracuje len každý N-tý, aby CPU stíhalo.
 * Korelácia (2 uhlopriečky) je ~41 000 násobení-sčítaní na blok. Pri 36 MHz a bloku
 * každých 2,56 ms (~92 000 cyklov) to bez optimalizácie nestačí, preto 2.
 * Nastav 1 až po zmeraní, že to s optimalizáciou -O2 stíha. */
#ifndef DOA_PROCESS_EVERY_NTH
#define DOA_PROCESS_EVERY_NTH    2U
#endif

/* Prahy - treba ich doladiť meraním na reálnom zariadení */
#define DOA_SILENCE_RMS          15.0f      /* [LSB ADC] pod touto úrovňou je "ticho" */
#define DOA_MIN_CORRELATION      0.30f      /* priemerný korelačný koeficient pre platný odhad */
#define DOA_SPEED_NORM_MIN       0.50f      /* kontrola konzistencie TDOA (ideálne 1.0) */
#define DOA_SPEED_NORM_MAX       1.50f

typedef enum
{
  DOA_STATUS_COLLECTING = 0,   /* zbierajú sa bloky, výsledok ešte nie je nový */
  DOA_STATUS_SILENCE,          /* ticho - uhol sa nezobrazuje */
  DOA_STATUS_LOW_QUALITY,      /* signál je, ale odhad nie je dôveryhodný */
  DOA_STATUS_OK                /* platný vyhladený uhol */
} doa_status_t;

typedef struct
{
  float        angle_deg;      /* vyhladený uhol 0..360 (0 = hore, rastie v smere hodinových ručičiek) */
  float        angle_raw_deg;  /* posledný nevyhladený odhad */
  float        level_rms;      /* úroveň signálu (RMS v LSB ADC) */
  float        quality;        /* priemerný korelačný koeficient 0..1 */
  doa_status_t status;
} doa_result_t;

typedef struct
{
  /* konštanty z geometrie (počíta doa_init) */
  float    pair_vec[DOA_NUM_PAIRS][2];   /* vektor medzi mikrofónmi dvojice [m] */
  int16_t  lag_max[DOA_NUM_PAIRS];       /* fyzikálne možné maximálne oneskorenie dvojice [vzorky] */
  float    inv_ata[2][2];                /* inverzia (A^T A) pre metódu najmenších štvorcov */

  /* pracovné dáta */
  int16_t  x[DOA_NUM_MICS][DOA_BLOCK_LEN];       /* aktuálny blok bez DC zložky */
  float    corr[DOA_NUM_PAIRS][DOA_NUM_LAGS];    /* korelácie sčítané cez bloky */
  float    energy[DOA_NUM_MICS];                 /* súčet x^2 cez bloky */
  float    tdoa_s[DOA_NUM_PAIRS];                /* posledné TDOA [s] (na ladenie) */
  uint8_t  active_blocks;                        /* koľko "nie tichých" blokov je sčítaných */
  uint8_t  silent_run;                           /* koľko tichých blokov po sebe */
  uint32_t block_counter;                        /* na preskakovanie blokov */

  /* história jednotkových vektorov pre kruhový priemer */
  float    hist_sin[DOA_SMOOTH_COUNT];
  float    hist_cos[DOA_SMOOTH_COUNT];
  uint8_t  hist_count;
  uint8_t  hist_idx;

  doa_result_t result;
} doa_t;

/** Príprava modulu: geometria, rozsahy oneskorení, vynulovanie stavov. */
void doa_init(doa_t *d);

/**
 * Spracovanie jedného bloku vzoriek: m[0] = M1, m[1] = M2, m[2] = M3, m[3] = M4.
 * DC zložku si modul odstráni sám (nevadí, ak je už odstránená).
 */
void doa_process_block(doa_t *d, const int16_t m[DOA_NUM_MICS][DOA_BLOCK_LEN]);

/** Posledný výsledok (uhol, úroveň, stav). */
const doa_result_t *doa_get_result(const doa_t *d);

#endif /* DOA_H_ */

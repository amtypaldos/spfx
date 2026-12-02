/* SP-1 FX — 4-band stereo EQ for DAC mode: bass shelf, two peaks, treble shelf. Plain C99.
 * eq_set_target() is cheap; gains move toward the target once per chunk, so changes are
 * click-free. DAC mode runs with a fixed digital headroom of EQ_HEADROOM_DB so that a boost
 * never has to turn anything else down; the app wins the level back in the headphone codec
 * (controls/volume.h). */
#ifndef SP1FX_EQ_H
#define SP1FX_EQ_H

#define EQ_BANDS 4
#define EQ_MAX_DB 12.0f        /* largest boost of any band */
#define EQ_HEADROOM_DB 12.0f   /* digital level drop while headroom is on */
/* fader positions within +-EQ_DEADZONE of the middle are exactly flat */
#define EQ_DEADZONE 0.04f

typedef struct {
	float cw[EQ_BANDS], alpha[EQ_BANDS]; /* fixed per band: cos(w0) and the RBJ alpha */
	float db[EQ_BANDS], tdb[EQ_BANDS];   /* current and target gain, dB */
	float b0[EQ_BANDS], b1[EQ_BANDS], b2[EQ_BANDS], a1[EQ_BANDS], a2[EQ_BANDS];
	float z[EQ_BANDS][2][2];             /* band, channel, transposed direct form II */
	float pre_db, tpre_db;               /* digital headroom, current and target (0 or -H) */
	float pre;                           /* linear form of pre_db */
} eq_t;

/* normalised fader position 0..1 -> gain in dB of that band (boost and cut ranges differ) */
float eq_fader_db(int band, float v);
void eq_init(eq_t *q, float sr);
/* v = four fader positions; on = 0 targets flat bands; headroom = 1 targets -EQ_HEADROOM_DB.
 * Band gains and headroom ramp at the same rate in dB, so together they never overshoot. */
void eq_set_target(eq_t *q, const float v[EQ_BANDS], int on, int headroom);
/* 1 when all bands are flat (current and target) */
int eq_bands_flat(const eq_t *q);
/* 1 when eq_process() would not change anything: bands flat and no headroom */
int eq_is_idle(const eq_t *q);
void eq_process(eq_t *q, float *l, float *r, int n);

#endif

/* SP-1 FX — 4-band stereo EQ for DAC mode: low shelf, two peaks, high shelf. Plain C99.
 * eq_set_target() is cheap; coefficients move toward the target once per chunk, so changes
 * are click-free. A flat EQ passes samples through untouched. */
#ifndef SP1FX_EQ_H
#define SP1FX_EQ_H

#define EQ_BANDS 4
#define EQ_MAX_DB 9.0f
/* fader positions within +-EQ_DEADZONE of the middle are exactly flat */
#define EQ_DEADZONE 0.04f

typedef struct {
	float cw[EQ_BANDS], alpha[EQ_BANDS]; /* fixed per band: cos(w0) and the RBJ alpha */
	float db[EQ_BANDS], tdb[EQ_BANDS];   /* current and target gain, dB */
	float b0[EQ_BANDS], b1[EQ_BANDS], b2[EQ_BANDS], a1[EQ_BANDS], a2[EQ_BANDS];
	float z[EQ_BANDS][2][2];             /* band, channel, transposed direct form II */
	float pre, tpre;                     /* linear pre-gain: headroom for the largest boost */
} eq_t;

/* normalised fader position 0..1 -> gain in dB */
float eq_fader_db(float v);
void eq_init(eq_t *q, float sr);
/* v = four fader positions; on = 0 targets a flat EQ */
void eq_set_target(eq_t *q, const float v[EQ_BANDS], int on);
/* 1 when current and target are flat: eq_process() would not change anything */
int eq_is_flat(const eq_t *q);
void eq_process(eq_t *q, float *l, float *r, int n);

#endif

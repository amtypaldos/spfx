/* Low-pass, High-pass, Band-pass and Notch: one state-variable filter core (Zavalishin TPT topology)
 * with input drive, compiled into four effects (ids FX_LOWPASS, FX_HIGHPASS, FX_BANDPASS, FX_NOTCH)
 * that differ only in the mode and the default cutoff/resonance. Coefficients are recomputed once per block with smoothed cutoff. The output gain
 * (a trim, -12..0 dB) is folded into the three output coefficients, so it costs nothing per sample.
 * Before the split this was one multimode effect with a Type parameter; see docs/PROTOCOL.md. */
#include "../fx.h"
#include "../util.h"

typedef struct {
	float sr;
	float p[4];
	int dirty;
	float lfc_cur, lfc_tgt; /* ln(cutoff Hz) */
	float k;
	float drive_cur, drive_tgt;
	float gain_cur, gain_tgt; /* linear output gain */
	float gain_p;             /* the normalised value gain_tgt was computed for (powf only when it changes) */
	int mode; /* MODE_* */
	float ic1[2], ic2[2];
} filter_t;

enum { MODE_LP, MODE_HP, MODE_BP, MODE_NOTCH, MODE_COUNT };

static const fx_param_desc PL[4] = {
	{"Cutoff", "Hz", 20.0f, 20000.0f, 900.0f, FX_SCALE_LOG, 0},
	{"Resonance", "%", 0.0f, 100.0f, 50.0f, FX_SCALE_LIN, 0},
	{"Drive", "%", 0.0f, 100.0f, 0.0f, FX_SCALE_LIN, 0},
	{"Output gain", "dB", -12.0f, 0.0f, 0.0f, FX_SCALE_LIN, 0},
};

static const fx_param_desc PH[4] = {
	{"Cutoff", "Hz", 20.0f, 20000.0f, 250.0f, FX_SCALE_LOG, 0},
	{"Resonance", "%", 0.0f, 100.0f, 35.0f, FX_SCALE_LIN, 0},
	{"Drive", "%", 0.0f, 100.0f, 0.0f, FX_SCALE_LIN, 0},
	{"Output gain", "dB", -12.0f, 0.0f, 0.0f, FX_SCALE_LIN, 0},
};

/* Band-pass: unity gain at the centre, so a high resonance narrows the band without getting louder */
static const fx_param_desc PB[4] = {
	{"Cutoff", "Hz", 20.0f, 20000.0f, 1000.0f, FX_SCALE_LOG, 0},
	{"Resonance", "%", 0.0f, 100.0f, 70.0f, FX_SCALE_LIN, 0},
	{"Drive", "%", 0.0f, 100.0f, 0.0f, FX_SCALE_LIN, 0},
	{"Output gain", "dB", -12.0f, 0.0f, 0.0f, FX_SCALE_LIN, 0},
};

static const fx_param_desc PN[4] = {
	{"Cutoff", "Hz", 20.0f, 20000.0f, 1000.0f, FX_SCALE_LOG, 0},
	{"Resonance", "%", 0.0f, 100.0f, 40.0f, FX_SCALE_LIN, 0},
	{"Drive", "%", 0.0f, 100.0f, 0.0f, FX_SCALE_LIN, 0},
	{"Output gain", "dB", -12.0f, 0.0f, 0.0f, FX_SCALE_LIN, 0},
};

static const fx_param_desc *const PTAB[MODE_COUNT] = {PL, PH, PB, PN};

static void update(filter_t *s)
{
	const fx_param_desc *P = PTAB[s->mode];
	s->lfc_tgt = logf(fx_param_map(&P[0], s->p[0]));
	float res = fx_param_map(&P[1], s->p[1]) * 0.01f;
	s->k = 1.4142f - 1.3142f * res; /* res 0 = Butterworth (Q 0.71), res 1 = Q 10 */
	s->drive_tgt = 1.0f + 7.0f * fx_param_map(&P[2], s->p[2]) * 0.01f;
	if (s->p[3] != s->gain_p) {
		s->gain_p = s->p[3];
		s->gain_tgt = powf(10.0f, fx_param_map(&P[3], s->p[3]) * 0.05f);
	}
	s->dirty = 0;
}

static void reset(void *st)
{
	filter_t *s = st;
	for (int c = 0; c < 2; c++) s->ic1[c] = s->ic2[c] = 0.0f;
}

static void init_common(filter_t *s, float sr, int mode)
{
	const fx_param_desc *P = PTAB[mode];
	s->sr = sr;
	s->mode = mode;
	s->gain_p = -1.0f; /* never equal to a normalised value: the first update computes the gain */
	for (int i = 0; i < 4; i++) s->p[i] = fx_param_unmap(&P[i], P[i].def);
	update(s);
	s->lfc_cur = s->lfc_tgt;
	s->drive_cur = s->drive_tgt;
	s->gain_cur = s->gain_tgt;
	reset(s);
}

static void init_lp(void *st, void *mem, float sr) { (void)mem; init_common(st, sr, MODE_LP); }
static void init_hp(void *st, void *mem, float sr) { (void)mem; init_common(st, sr, MODE_HP); }
static void init_bp(void *st, void *mem, float sr) { (void)mem; init_common(st, sr, MODE_BP); }
static void init_notch(void *st, void *mem, float sr) { (void)mem; init_common(st, sr, MODE_NOTCH); }

static void set_param(void *st, int i, float v)
{
	filter_t *s = st;
	if (i < 0 || i > 3) return;
	s->p[i] = v;
	s->dirty = 1;
}

static void process(void *st, float *l, float *r, int n)
{
	filter_t *s = st;
	if (s->dirty) update(s);
	s->lfc_cur += 0.4f * (s->lfc_tgt - s->lfc_cur);
	s->drive_cur += 0.4f * (s->drive_tgt - s->drive_cur);
	s->gain_cur += 0.4f * (s->gain_tgt - s->gain_cur);
	float fc = expf(s->lfc_cur);
	float fmax = 0.45f * s->sr;
	if (fc > fmax) fc = fmax;
	float g = tanf(FX_PI * fc / s->sr);
	float k = s->k;
	float a1 = 1.0f / (1.0f + g * (g + k));
	float a2 = g * a1, a3 = g * a2;
	float dg = s->drive_cur;
	int use_drive = dg > 1.001f;
	float comp = use_drive ? 1.0f / sqrtf(dg) : 1.0f;
	/* output = c0*v0 + c1*v1 + c2*v2 for every mode (no per-sample switch) */
	const float og = s->gain_cur;
	float c0, c1, c2;
	switch (s->mode) {
	case MODE_HP: c0 = og; c1 = -k * og; c2 = -og; break;
	case MODE_BP: c0 = 0.0f; c1 = k * og; c2 = 0.0f; break;    /* unity-gain peak */
	case MODE_NOTCH: c0 = og; c1 = -k * og; c2 = 0.0f; break;
	default: c0 = 0.0f; c1 = 0.0f; c2 = og; break;             /* low-pass */
	}
	float *ch[2] = {l, r};

	for (int c = 0; c < 2; c++) {
		float ic1 = s->ic1[c], ic2 = s->ic2[c];
		float *x = ch[c];
		if (use_drive) {
			for (int i = 0; i < n; i++) {
				float v0 = fx_softclip(x[i] * dg) * comp;
				float v3 = v0 - ic2;
				float v1 = a1 * ic1 + a2 * v3;
				float v2 = ic2 + a2 * ic1 + a3 * v3;
				ic1 = 2.0f * v1 - ic1;
				ic2 = 2.0f * v2 - ic2;
				x[i] = c0 * v0 + c1 * v1 + c2 * v2;
			}
		} else {
			for (int i = 0; i < n; i++) {
				float v0 = x[i];
				float v3 = v0 - ic2;
				float v1 = a1 * ic1 + a2 * v3;
				float v2 = ic2 + a2 * ic1 + a3 * v3;
				ic1 = 2.0f * v1 - ic1;
				ic2 = 2.0f * v2 - ic2;
				x[i] = c0 * v0 + c1 * v1 + c2 * v2;
			}
		}
		s->ic1[c] = fx_flush(ic1);
		s->ic2[c] = fx_flush(ic2);
	}
}

const fx_desc fx_desc_lowpass = {
	FX_LOWPASS, "Low-pass", 4, PL, sizeof(filter_t), 0, 130, 0, FX_MIX_CROSSFADE, 1,
	init_lp, reset, set_param, process,
};

const fx_desc fx_desc_highpass = {
	FX_HIGHPASS, "High-pass", 4, PH, sizeof(filter_t), 0, 130, 0, FX_MIX_CROSSFADE, 1,
	init_hp, reset, set_param, process,
};

const fx_desc fx_desc_bandpass = {
	FX_BANDPASS, "Band-pass", 4, PB, sizeof(filter_t), 0, 130, 0, FX_MIX_CROSSFADE, 1,
	init_bp, reset, set_param, process,
};

const fx_desc fx_desc_notch = {
	FX_NOTCH, "Notch", 4, PN, sizeof(filter_t), 0, 130, 0, FX_MIX_CROSSFADE, 1,
	init_notch, reset, set_param, process,
};

/* DAC mode EQ. Biquads from the RBJ audio EQ cookbook (public formulas), shelf slope 1. */
#include "eq.h"
#include "util.h"

/*                                   bass     low mid  presence treble */
static const float F0[EQ_BANDS]    = {120.0f,  400.0f,  3000.0f, 7000.0f};
static const float QF[EQ_BANDS]    = {0.707f,  0.8f,    0.8f,    0.707f};
static const float BOOST[EQ_BANDS] = {12.0f,   8.0f,    8.0f,    10.0f};
static const float CUT[EQ_BANDS]   = {12.0f,   10.0f,   10.0f,   12.0f};
/* per-chunk (64 frames, 1.33 ms) smoothing step toward the target gain */
#define EQ_SMOOTH 0.06f

static int shelf(int b) { return b == 0 || b == EQ_BANDS - 1; }

float eq_fader_db(int band, float v)
{
	if (band < 0 || band >= EQ_BANDS || !(v >= 0.0f && v <= 1.0f)) return 0.0f;
	const float d = v - 0.5f, a = fabsf(d);
	if (a <= EQ_DEADZONE) return 0.0f;
	float t = (a - EQ_DEADZONE) / (0.5f - EQ_DEADZONE);
	if (t > 1.0f) t = 1.0f;
	return d < 0.0f ? -t * CUT[band] : t * BOOST[band];
}

static void coefs(eq_t *q, int b)
{
	const float A = powf(10.0f, q->db[b] / 40.0f), cw = q->cw[b], al = q->alpha[b];
	float b0, b1, b2, a0, a1, a2;
	if (!shelf(b)) {
		b0 = 1.0f + al * A; b1 = -2.0f * cw; b2 = 1.0f - al * A;
		a0 = 1.0f + al / A; a1 = -2.0f * cw; a2 = 1.0f - al / A;
	} else {
		const float s = 2.0f * sqrtf(A) * al, p = A + 1.0f, m = A - 1.0f;
		const float k = b == 0 ? 1.0f : -1.0f; /* the high shelf mirrors the low shelf */
		b0 = A * (p - k * m * cw + s);
		b1 = k * 2.0f * A * (m - k * p * cw);
		b2 = A * (p - k * m * cw - s);
		a0 = p + k * m * cw + s;
		a1 = k * -2.0f * (m + k * p * cw);
		a2 = p + k * m * cw - s;
	}
	const float n = 1.0f / a0;
	q->b0[b] = b0 * n; q->b1[b] = b1 * n; q->b2[b] = b2 * n;
	q->a1[b] = a1 * n; q->a2[b] = a2 * n;
}

void eq_init(eq_t *q, float sr)
{
	memset(q, 0, sizeof *q);
	for (int b = 0; b < EQ_BANDS; b++) {
		const float w = 2.0f * FX_PI * F0[b] / sr, sw = sinf(w);
		q->cw[b] = cosf(w);
		q->alpha[b] = sw / (2.0f * QF[b]);
		coefs(q, b);
	}
	q->pre = 1.0f;
}

void eq_set_target(eq_t *q, const float v[EQ_BANDS], int on, int headroom)
{
	for (int b = 0; b < EQ_BANDS; b++) q->tdb[b] = on ? eq_fader_db(b, v[b]) : 0.0f;
	q->tpre_db = headroom ? -EQ_HEADROOM_DB : 0.0f;
}

int eq_bands_flat(const eq_t *q)
{
	for (int b = 0; b < EQ_BANDS; b++)
		if (q->db[b] != 0.0f || q->tdb[b] != 0.0f) return 0;
	return 1;
}

int eq_is_idle(const eq_t *q)
{
	return q->pre_db == 0.0f && q->tpre_db == 0.0f && eq_bands_flat(q);
}

static float approach(float x, float target)
{
	x += EQ_SMOOTH * (target - x);
	return fabsf(x - target) < 0.02f ? target : x;
}

void eq_process(eq_t *q, float *l, float *r, int n)
{
	/* headroom, ramped across the chunk */
	float next = q->pre;
	if (q->pre_db != q->tpre_db) {
		q->pre_db = approach(q->pre_db, q->tpre_db);
		next = q->pre_db == 0.0f ? 1.0f : powf(10.0f, q->pre_db / 20.0f);
	}
	if (q->pre != 1.0f || next != 1.0f) {
		const float step = (next - q->pre) / (float)(n > 0 ? n : 1);
		float g = q->pre;
		for (int i = 0; i < n; i++) {
			g += step;
			const float k = i == n - 1 ? next : g;
			l[i] *= k;
			r[i] *= k;
		}
		q->pre = next;
	}
	float *ch[2] = {l, r};
	for (int b = 0; b < EQ_BANDS; b++) {
		if (q->db[b] != q->tdb[b]) {
			q->db[b] = approach(q->db[b], q->tdb[b]);
			coefs(q, b);
		}
		if (q->db[b] == 0.0f && q->tdb[b] == 0.0f) { /* flat band: skipped */
			memset(q->z[b], 0, sizeof q->z[b]);
			continue;
		}
		const float b0 = q->b0[b], b1 = q->b1[b], b2 = q->b2[b], a1 = q->a1[b], a2 = q->a2[b];
		for (int c = 0; c < 2; c++) {
			float z1 = q->z[b][c][0], z2 = q->z[b][c][1];
			float *x = ch[c];
			for (int i = 0; i < n; i++) {
				const float in = x[i], y = b0 * in + z1;
				z1 = b1 * in - a1 * y + z2;
				z2 = b2 * in - a2 * y;
				x[i] = y;
			}
			q->z[b][c][0] = fx_flush(z1);
			q->z[b][c][1] = fx_flush(z2);
		}
	}
}

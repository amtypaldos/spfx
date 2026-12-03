#include "volume.h"
#include <math.h>

float vol_step(float m, int dir)
{
	if (!(m == m)) m = 0.0f;
	if (m < 0.0f) m = 0.0f;
	if (m > 1.0f) m = 1.0f;
	float pos = m * (float)VOL_STEPS;
	float k;
	/* tolerance so a value already on the grid (after float rounding) counts as on it */
	if (dir > 0) k = floorf(pos + 1e-3f) + 1.0f;
	else if (dir < 0) k = ceilf(pos - 1e-3f) - 1.0f;
	else k = roundf(pos);
	if (k < 0.0f) k = 0.0f;
	if (k > (float)VOL_STEPS) k = (float)VOL_STEPS;
	return k / (float)VOL_STEPS;
}

float vol_master_db(float m)
{
	if (!(m >= VOL_MUTE_BELOW)) return -200.0f;
	if (m > 1.0f) m = 1.0f;
	return (m - 1.0f) * VOL_DB_RANGE;
}

float vol_out_dbfs(float m, float trim_db)
{
	float g = vol_master_db(m);
	return g <= -200.0f ? g : g + trim_db;
}

out_levels_t vol_out_levels(int mode, int jack)
{
	out_levels_t l;
	if (!jack) {
		l.mix_att_db = OUT_HP_MIX_ATT_DB;
		l.trim_db = OUT_SPK_TRIM_DB;
	} else if (mode == OUT_MODE_LINE) {
		l.mix_att_db = OUT_LINE_MIX_ATT_DB;
		l.trim_db = OUT_LINE_TRIM_DB;
	} else if (mode == OUT_MODE_LOUD) {
		l.mix_att_db = OUT_LOUD_MIX_ATT_DB;
		l.trim_db = OUT_LOUD_TRIM_DB;
	} else {
		l.mix_att_db = OUT_HP_MIX_ATT_DB;
		l.trim_db = OUT_HP_TRIM_DB;
	}
	return l;
}

int vol_mode_extra_db(int mode)
{
	out_levels_t m = vol_out_levels(mode, 1), h = vol_out_levels(OUT_MODE_HP, 1);
	return (h.mix_att_db - m.mix_att_db) + (m.trim_db - h.trim_db);
}

int vol_line_extra_db(void)
{
	return vol_mode_extra_db(OUT_MODE_LINE);
}

float vol_master_for_mode_switch(float m, int from, int to)
{
	if (!(m == m)) m = 0.0f;
	const int up = vol_mode_extra_db(to) - vol_mode_extra_db(from);
	if (up <= 0) return vol_step(m, 0);
	float n = m - (float)up / VOL_DB_RANGE;
	if (n < 0.0f) n = 0.0f;
	/* round DOWN to the grid: never louder than before */
	float k = floorf(n * (float)VOL_STEPS + 1e-3f);
	return k / (float)VOL_STEPS;
}

int vol_next_out_mode(int mode)
{
	switch (mode) {
	case OUT_MODE_HP: return OUT_MODE_LOUD;
	case OUT_MODE_LOUD: return OUT_MODE_LINE;
	default: return OUT_MODE_HP;
	}
}

int vol_dac_shift_db(int mode, int jack)
{
	if (!jack) return 0;
	int room = vol_out_levels(mode, 1).mix_att_db - OUT_LOUD_MIX_ATT_DB;
	if (room < 0) room = 0;
	return room < OUT_DAC_SHIFT_DB ? room : OUT_DAC_SHIFT_DB;
}

int vol_dac_step(vol_dac_t *s, uint32_t now, int dac_mode, int mode, int jack)
{
	const int want = dac_mode ? vol_dac_shift_db(mode, jack) : 0;
	if (want == s->shift_db) {
		s->waiting = 0;
		return -1;
	}
	const int up = want > s->shift_db;
	if (!s->waiting) {
		s->waiting = 1;
		s->t0 = now;
		s->wait_ms = up ? OUT_DAC_SHIFT_DELAY_MS : 0u;
	} else if (!up && s->wait_ms == OUT_DAC_SHIFT_DELAY_MS) {
		s->wait_ms = 0u; /* a pending raise turned into a lowering: now */
	}
	return now - s->t0 >= s->wait_ms ? want : -1;
}

void vol_dac_done(vol_dac_t *s, uint32_t now, int shift_db, int ok)
{
	if (ok || shift_db > s->shift_db) s->shift_db = shift_db; /* a half-done raise counts */
	s->waiting = !ok;
	s->t0 = now;
	s->wait_ms = OUT_DAC_RETRY_MS;
}

int vol_dac_limit(vol_dac_t *s, int mode, int jack)
{
	const int max = vol_dac_shift_db(mode, jack);
	if (s->shift_db > max) s->shift_db = max;
	s->waiting = 0;
	return s->shift_db;
}

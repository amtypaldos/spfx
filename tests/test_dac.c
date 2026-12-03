/* DAC mode: gesture, controller behaviour, EQ response, clean path, LEDs. (Storage: test_storage.c.) */
#include "t.h"
#include "../firmware/controls/controller.h"
#include "../firmware/controls/volume.h"
#include "../firmware/protocol/protocol.h"
#include <math.h>
#include <string.h>

#define SR 48000.0f
static engine_t eng;
static controller_t ui;
static uint8_t pool[150 * 1024] __attribute__((aligned(8)));
static float fad[4];
static uint32_t T;
#define B(x) BTN_BIT(x)

static void setup(void)
{
	engine_init(&eng, pool, sizeof pool, SR, 850);
	engine_config_t c;
	engine_config_default(&c);
	engine_apply_config(&eng, &c);
	controller_init(&ui, &eng);
	for (int i = 0; i < 4; i++) fad[i] = 0.5f;
	T = 1000;
}
static void hold(uint16_t mask, uint32_t ms)
{
	for (uint32_t t = 0; t < ms; t += 8) { T += 8; controller_tick(&ui, T, mask, fad); }
}
static void toggle_dac(void) { hold(B(BTN_PLAY), GESTURE_PLAY_HOLD_MS + 40); hold(0, 80); }

/* run a sine through the engine; returns output peak / input peak once settled */
static float response(float hz, float amp)
{
	float l[64], r[64], pk = 0.0f;
	double ph = 0.0, inc = 2.0 * 3.14159265358979 * hz / SR;
	for (int k = 0; k < 1500; k++) {
		for (int i = 0; i < 64; i++) { l[i] = r[i] = amp * (float)sin(ph); ph += inc; }
		engine_process(&eng, l, r, l, r, 64);
		if (k >= 1000)
			for (int i = 0; i < 64; i++) if (fabsf(l[i]) > pk) pk = fabsf(l[i]);
	}
	return pk / amp;
}
static float db(float x) { return 20.0f * log10f(x); }

static void dac_on(void)
{
	setup();
	engine_set_master(&eng, 1.0f);
	engine_set_dac(&eng, 1);
}

static void test_hold_enters_and_leaves(void)
{
	setup();
	hold(B(BTN_PLAY), 80); hold(0, 40);
	CHECK(eng.cfg.global_bypass == 1 && eng.cfg.dac_mode == 0); /* tap unchanged */
	hold(B(BTN_PLAY), 80); hold(0, 40);
	CHECK(eng.cfg.global_bypass == 0);
	hold(B(BTN_PLAY), 2000); hold(0, 80); /* released early: neither */
	CHECK(eng.cfg.global_bypass == 0 && eng.cfg.dac_mode == 0);
	toggle_dac();
	CHECK(eng.cfg.dac_mode == 1 && eng.cfg.global_bypass == 0 && eng.duck == 0);
	hold(B(BTN_PLAY), 8000); hold(0, 80); /* one switch per hold */
	CHECK(eng.cfg.dac_mode == 0 && eng.cfg.global_bypass == 0);
}

static void test_parked_faders_leave_eq_flat(void)
{
	setup();
	fad[0] = 0.0f; fad[1] = 1.0f; fad[2] = 0.8f; fad[3] = 0.0f;
	hold(0, 200);
	toggle_dac(); hold(0, 2000);
	for (int b = 0; b < EQ_BANDS; b++) CHECK(eng.cfg.eq[b] == 0.5f); /* soft takeover: nothing jumps */
}

static void test_other_button_cancels(void)
{
	const int other[] = {BTN_VOLUP, BTN_T1, BTN_FWD, BTN_FN};
	for (int k = 0; k < 4; k++) {
		setup();
		hold(B(BTN_PLAY), 1000);
		hold(B(BTN_PLAY) | B(other[k]), 40);
		hold(B(BTN_PLAY), 3000);
		hold(0, 80);
		CHECK(eng.cfg.dac_mode == 0 && eng.cfg.global_bypass == 0);
	}
}

static void test_leds_fill_then_flash(void)
{
	setup();
	led_frame_t f;
	hold(B(BTN_PLAY), 400);
	CHECK(controller_playhold_count(&ui, T) == 0);
	for (int n = 1; n <= 4; n++) {
		while (T - ui.gest.play_t < (uint32_t)n * GESTURE_PLAY_STEP_MS) hold(B(BTN_PLAY), 8);
		controller_leds(&ui, T, &f);
		for (int i = 0; i < 4; i++) CHECK(f.track[i] == (i < n ? 255 : 0)); /* left to right */
	}
	while (!ui.dac_flash_on) hold(B(BTN_PLAY), 8);
	controller_leds(&ui, ui.dac_flash_t0 + 10, &f);
	for (int i = 0; i < 4; i++) CHECK(f.track[i] == 255 && f.play[i] == 255);
	controller_leds(&ui, ui.dac_flash_t0 + 60, &f);
	for (int i = 0; i < 4; i++) CHECK(f.track[i] == 0 && f.play[i] == 0);
}

static void test_faders_are_eq_and_effects_locked(void)
{
	setup();
	toggle_dac();
	const engine_config_t before = eng.cfg;
	for (int i = 0; i < 4; i++) fad[i] = 0.5f;
	hold(0, 40);
	fad[0] = 0.9f; fad[3] = 0.1f;
	hold(0, 80);
	CHECK_NEAR(eng.cfg.eq[0], 0.9f, 1e-6);
	CHECK_NEAR(eng.cfg.eq[3], 0.1f, 1e-6);
	CHECK(memcmp(before.wet, eng.cfg.wet, sizeof before.wet) == 0);
	hold(B(BTN_T2), 80); hold(0, 40);                          /* bypass tap */
	hold(B(BTN_FN), 40); hold(B(BTN_FN) | B(BTN_T1), 40); hold(0, 40); /* edit mode */
	hold(B(BTN_T1), 100); hold(B(BTN_T1) | B(BTN_FWD), 40); hold(0, 40); /* effect change */
	CHECK(ui.mode == UI_PERFORM);
	CHECK(memcmp(before.bypass, eng.cfg.bypass, sizeof before.bypass) == 0);
	CHECK(memcmp(before.fx_id, eng.cfg.fx_id, sizeof before.fx_id) == 0);
	hold(B(BTN_PLAY), 80); hold(0, 40);
	CHECK(eng.cfg.dac_flat == 1 && eng.cfg.global_bypass == 0);
	hold(B(BTN_PLAY), 80); hold(0, 40);
	CHECK(eng.cfg.dac_flat == 0);
	/* leaving: the faders must pick the wet levels up again, nothing jumps */
	toggle_dac();
	CHECK(eng.cfg.dac_mode == 0);
	CHECK(memcmp(before.wet, eng.cfg.wet, sizeof before.wet) == 0);
	/* the EQ survives a config apply (preset, companion) */
	engine_config_t c;
	engine_config_default(&c);
	engine_apply_config(&eng, &c);
	CHECK_NEAR(eng.cfg.eq[0], 0.9f, 1e-6);
}

static void test_flat_is_just_the_headroom(void)
{
	dac_on();
	float l[64], r[64], il[64];
	const float g = powf(10.0f, -EQ_HEADROOM_DB / 20.0f);
	for (int k = 0; k < 600; k++) {
		for (int i = 0; i < 64; i++) il[i] = (float)(((k * 64 + i) * 7919) % 65536 - 32768) / 32768.0f;
		memcpy(l, il, sizeof l); memcpy(r, il, sizeof r);
		engine_process(&eng, l, r, l, r, 64);
		if (k > 500) for (int i = 0; i < 64; i++) CHECK(l[i] == il[i] * g && r[i] == l[i]);
	}
}

static void test_eq_response(void)
{
	/* flat DAC mode sits at -12 dB digital; every band moves from there and nothing ducks */
	const float f[4] = {30.0f, 400.0f, 3000.0f, 18000.0f};
	const float up[4] = {12.0f, 8.0f, 8.0f, 10.0f}, down[4] = {12.0f, 10.0f, 10.0f, 12.0f};
	for (int b = 0; b < 4; b++) {
		const float other = b < 2 ? 12000.0f : 40.0f;
		dac_on();
		const float base = db(response(other, 0.25f));
		CHECK_NEAR(base, -EQ_HEADROOM_DB, 0.05f);
		engine_set_eq(&eng, b, 1.0f);
		CHECK_NEAR(db(response(f[b], 0.25f)), -EQ_HEADROOM_DB + up[b], 0.8f);
		CHECK_NEAR(db(response(other, 0.25f)), base, 0.8f);
		CHECK(response(f[b], 1.0f) <= 1.0f);
		engine_set_eq(&eng, b, 0.0f);
		CHECK_NEAR(db(response(f[b], 0.25f)), -EQ_HEADROOM_DB - down[b], 0.8f);
	}
	/* bass punch: still strong at kick-drum frequencies, gone by the vocal range */
	dac_on();
	engine_set_eq(&eng, 0, 1.0f);
	CHECK(db(response(60.0f, 0.25f)) > -EQ_HEADROOM_DB + 11.0f);
	CHECK_NEAR(db(response(1000.0f, 0.25f)), -EQ_HEADROOM_DB, 0.5f);
	/* all four up together stay within the headroom */
	for (int b = 1; b < 4; b++) engine_set_eq(&eng, b, 1.0f);
	for (float hz = 20.0f; hz < 20000.0f; hz *= 1.25f) CHECK(db(response(hz, 0.1f)) < 0.15f);
	CHECK(eq_fader_db(0, 0.5f) == 0.0f && eq_fader_db(0, 0.53f) == 0.0f);
	CHECK_NEAR(eq_fader_db(0, 1.0f), 12.0f, 1e-4);
	CHECK_NEAR(eq_fader_db(2, 0.0f), -10.0f, 1e-4);
	engine_set_dac_flat(&eng, 1);
	CHECK_NEAR(db(response(60.0f, 0.25f)), -EQ_HEADROOM_DB, 0.05f);
}

static void test_headroom_hold(void)
{
	dac_on();
	engine_set_headroom_hold(&eng, 1);
	engine_set_dac(&eng, 0);
	CHECK_NEAR(db(response(1000.0f, 0.25f)), -EQ_HEADROOM_DB, 0.05f); /* codec still raised */
	engine_set_headroom_hold(&eng, 0);
	CHECK_NEAR(db(response(1000.0f, 0.25f)), 0.0f, 0.05f);
}

static void test_codec_shift_order(void)
{
	CHECK(vol_dac_shift_db(OUT_MODE_HP, 1) == 12);
	CHECK(vol_dac_shift_db(OUT_MODE_LOUD, 1) == 0 && vol_dac_shift_db(OUT_MODE_LINE, 1) == 0);
	CHECK(vol_dac_shift_db(OUT_MODE_HP, 0) == 0);
	vol_dac_t s = {0};
	CHECK(vol_dac_step(&s, 1000, 0, OUT_MODE_HP, 1) == -1);
	CHECK(vol_dac_step(&s, 1000, 1, OUT_MODE_HP, 1) == -1); /* raise waits */
	CHECK(vol_dac_step(&s, 1119, 1, OUT_MODE_HP, 1) == -1);
	CHECK(vol_dac_step(&s, 1120, 1, OUT_MODE_HP, 1) == 12);
	vol_dac_done(&s, 1120, 12, 1);
	CHECK(s.shift_db == 12 && vol_dac_step(&s, 1200, 1, OUT_MODE_HP, 1) == -1);
	CHECK(vol_dac_step(&s, 2000, 0, OUT_MODE_HP, 1) == 0); /* lowering at once */
	vol_dac_done(&s, 2000, 0, 0);                          /* write failed: keep the hold */
	CHECK(s.shift_db == 12 && vol_dac_step(&s, 2100, 0, OUT_MODE_HP, 1) == -1);
	CHECK(vol_dac_step(&s, 2500, 0, OUT_MODE_HP, 1) == 0);
	vol_dac_done(&s, 2500, 0, 1);
	CHECK(s.shift_db == 0);
	s.shift_db = 12; /* switching to Loud while raised: the full level write drops the raise */
	CHECK(vol_dac_limit(&s, OUT_MODE_LOUD, 1) == 0 && s.shift_db == 0);
	/* never above the Loud mode's codec level */
	for (int m = 0; m < OUT_MODE_COUNT; m++)
		CHECK(vol_out_levels(m, 1).mix_att_db - vol_dac_shift_db(m, 1) >=
		      (m == OUT_MODE_LINE ? 0 : OUT_LOUD_MIX_ATT_DB));
}

static void test_scaled_takeover(void)
{
	/* value flat, fader parked at the bottom: the first movement already counts */
	takeover_t t;
	float v = 0.5f, prev = 0.5f;
	takeover_arm(&t, 0.5f);
	CHECK(takeover_scale_update(&t, 0.0f, &v) == 0);
	CHECK(takeover_scale_update(&t, 0.1f, &v) == 1 && v > 0.54f && v < 0.57f);
	for (float p = 0.12f; p <= 1.0f; p += 0.02f) {
		prev = v;
		if (takeover_scale_update(&t, p, &v)) CHECK(v >= prev && v - prev < 0.06f);
	}
	(void)takeover_scale_update(&t, 1.0f, &v);
	CHECK(t.picked && v > 0.99f); /* fader and value meet at the end stop */
	/* parked at the top, pulled down */
	takeover_arm(&t, 0.5f);
	v = 0.5f;
	takeover_scale_update(&t, 1.0f, &v);
	CHECK(takeover_scale_update(&t, 0.9f, &v) == 1 && v < 0.47f);
	/* jitter does nothing */
	takeover_arm(&t, 0.5f);
	takeover_scale_update(&t, 0.1f, &v);
	CHECK(takeover_scale_update(&t, 0.105f, &v) == 0);
}

static uint8_t sent[2048];
static size_t sent_n;
static void tx(void *ctx, const uint8_t *b, size_t n) { if (sent_n + n <= sizeof sent) { memcpy(sent + sent_n, b, n); sent_n += n; } }
static proto_t pr;
/* returns the payload length of the first frame of `type` in what was sent, -1 if none */
static int sent_frame(uint8_t type, uint8_t *pay)
{
	static uint8_t body[PROTO_MAX_BODY];
	size_t a = 0;
	for (size_t i = 0; i < sent_n; i++) {
		if (sent[i]) continue;
		proto_frame_t f;
		if (proto_parse_frame(sent + a, i - a, body, &f) == 0 && f.type == type) { memcpy(pay, f.payload, f.len); return f.len; }
		a = i + 1;
	}
	return -1;
}
static void request(uint8_t type, const uint8_t *pl, size_t n)
{
	uint8_t fr[PROTO_MAX_FRAME];
	sent_n = 0;
	proto_rx(&pr, fr, proto_build_frame(type, 1, pl, n, fr, sizeof fr));
}

static void test_protocol_dac(void)
{
	setup();
	const proto_config_t pc = {.eng = &eng, .ctl = &ui, .tx = tx, .caps = PROTO_CAPS_RC6 | PROTO_CAP_DAC};
	proto_init(&pr, &pc);
	uint8_t pay[PROTO_MAX_BODY];
	const uint8_t on[2] = {1, 0}, eq[3] = {1, 0xFF, 0xFF}, bad[3] = {4, 0, 0};
	request(PT_SET_DAC, on, 2);
	CHECK(sent_frame(PT_RESULT, pay) == 2 && pay[1] == PR_OK && eng.cfg.dac_mode == 1);
	request(PT_SET_EQ, eq, 3);
	CHECK(sent_frame(PT_RESULT, pay) == 2 && pay[1] == PR_OK && eng.cfg.eq[1] == 1.0f);
	request(PT_SET_EQ, bad, 3);
	CHECK(sent_frame(PT_RESULT, pay) == 2 && pay[1] == PR_BAD_ARG);
	request(PT_GET_STATE, 0, 0);
	const int n = sent_frame(PT_STATE, pay);
	CHECK(n == store_payload_len() + 3 + 10);
	CHECK(n > 0 && pay[n - 10] == 1 && pay[n - 9] == 0 && pay[n - 6] == 0xFF && pay[n - 5] == 0xFF);
	/* a change made on the device is announced */
	sent_n = 0;
	toggle_dac();
	proto_tick(&pr, T);
	CHECK(sent_frame(PT_EVENT, pay) == 3 && pay[0] == PT_SET_DAC && pay[1] == 0);
}

int main(void)
{
	RUN(test_hold_enters_and_leaves);
	RUN(test_parked_faders_leave_eq_flat);
	RUN(test_other_button_cancels);
	RUN(test_leds_fill_then_flash);
	RUN(test_faders_are_eq_and_effects_locked);
	RUN(test_flat_is_just_the_headroom);
	RUN(test_headroom_hold);
	RUN(test_codec_shift_order);
	RUN(test_scaled_takeover);
	RUN(test_eq_response);
	RUN(test_protocol_dac);
	T_DONE();
}

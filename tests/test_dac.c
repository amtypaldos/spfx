/* DAC mode: gesture, controller behaviour, EQ response, clean path, LEDs. (Storage: test_storage.c.) */
#include "t.h"
#include "../firmware/controls/controller.h"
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

static void test_flat_is_bit_exact(void)
{
	dac_on();
	float l[64], r[64], il[64];
	for (int k = 0; k < 400; k++) {
		for (int i = 0; i < 64; i++) il[i] = (float)(((k * 64 + i) * 7919) % 65536 - 32768) / 32768.0f;
		memcpy(l, il, sizeof l); memcpy(r, il, sizeof r);
		engine_process(&eng, l, r, l, r, 64);
		if (k > 300) CHECK(memcmp(l, il, sizeof l) == 0 && memcmp(r, il, sizeof r) == 0);
	}
}

static void test_eq_response(void)
{
	const float f[4] = {30.0f, 350.0f, 3000.0f, 18000.0f};
	for (int b = 0; b < 4; b++) {
		dac_on();
		engine_set_eq(&eng, b, 0.0f);
		CHECK_NEAR(db(response(f[b], 0.25f)), -9.0f, 0.7f);
		dac_on();
		engine_set_eq(&eng, b, 1.0f);
		/* a boost comes with the same pre-gain cut: the boosted band stays at unity ... */
		CHECK_NEAR(db(response(f[b], 0.25f)), 0.0f, 0.7f);
		/* ... and the rest drops by it */
		CHECK_NEAR(db(response(b < 2 ? 12000.0f : 100.0f, 0.25f)), -9.0f, 0.8f);
		CHECK(response(f[b], 1.0f) <= 1.0f);
	}
	CHECK(eq_fader_db(0.5f) == 0.0f && eq_fader_db(0.53f) == 0.0f);
	CHECK_NEAR(eq_fader_db(1.0f), 9.0f, 1e-4);
	dac_on();
	engine_set_eq(&eng, 1, 0.0f);
	engine_set_dac_flat(&eng, 1);
	CHECK_NEAR(db(response(350.0f, 0.25f)), 0.0f, 0.01f);
}

int main(void)
{
	RUN(test_hold_enters_and_leaves);
	RUN(test_other_button_cancels);
	RUN(test_leds_fill_then_flash);
	RUN(test_faders_are_eq_and_effects_locked);
	RUN(test_flat_is_bit_exact);
	RUN(test_eq_response);
	T_DONE();
}

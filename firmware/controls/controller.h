/* SP-1 FX — UI controller: maps gestures and faders onto the engine and renders
 * the monochrome LEDs. Hardware-independent; tested on the host. */
#ifndef SP1FX_CONTROLLER_H
#define SP1FX_CONTROLLER_H

#include "controls.h"
#include "volume.h"
#include "../dsp/engine.h"
#include "../storage/config_store.h"

typedef enum { UI_PERFORM = 0, UI_EDIT = 1 } ui_mode;

/* 8 single-colour LEDs, 0..255 brightness each. */
typedef struct {
	uint8_t track[4]; /* LED next to each fader */
	uint8_t play[4];  /* four LEDs between PLAY and FUNCTION */
} led_frame_t;

/* Device-originated change events (additive API, consumed by the companion protocol).
 * Filled wherever the controller changes state on its own; host-originated changes made
 * directly through engine_* never appear here. */
typedef enum {
	CTL_EV_WET = 1,           /* slot, v */
	CTL_EV_PARAM,             /* slot, a = param idx, v */
	CTL_EV_BYPASS,            /* slot, a = on */
	CTL_EV_SLOT_FX,           /* slot, a = fx id */
	CTL_EV_GLOBAL_BYPASS,     /* a = on */
	CTL_EV_MASTER,            /* v */
	CTL_EV_ADMISSION,         /* slot, a = rejected fx id, b = engine_status */
	CTL_EV_PRESET,            /* a = preset index just loaded: the host should re-read the whole state */
	CTL_EV_DAC,               /* a = DAC mode on, b = EQ off for comparison */
	CTL_EV_EQ                 /* slot = EQ band, v = fader position */
} ctl_event_kind;

typedef struct {
	uint8_t kind, slot, a, b;
	float v;
} ctl_event_t;

#define CTL_EVENT_CAP 32 /* ring; when full the oldest event is dropped and ev_dropped counts it */

typedef struct {
	engine_t *eng;
	debounce_t deb;
	gesture_t gest;
	takeover_t to[4];
	ui_mode mode;
	int edit_slot;

	int held_slot;       /* channel currently held, -1 if none */
	uint32_t held_since;
	int cursor[4];       /* effect index being browsed per slot while a channel is held */
	int selecting;       /* rocker used during current hold */
	uint32_t err_until;  /* admission-error LED pattern end time */
	uint32_t flash_until;/* effect-change confirmation flash */
	int last_master_step;
	uint32_t vol_until;  /* VOL+/VOL- pressed: show the volume bar on the PLAY-side LEDs until then */

	/* DAC mode switch: the output fades out, the mode changes, it fades back in */
	int dac_pending;       /* 1 while that fade-out runs */
	uint32_t dac_apply_at, dac_flash_t0;
	int dac_flash_on;      /* the all-LED confirmation flash is running (from dac_flash_t0) */

	int power_off_request;
	int out_level_request; /* VOL+ and VOL- held: the app switches the level, clears this and calls
	                        * controller_show_out_level (or sets err_until to refuse) */
	int out_level_on, out_level_shown;
	uint32_t out_level_t0;
	uint32_t change_seq; /* increments on any user-visible state change (companion / persistence) */
	uint32_t last_change_ms;

	/* presets (FN + rocker). The list is supplied by the app: factory presets, then user presets. */
	int preset_count;
	int (*preset_fill)(void *ctx, int idx, store_data_t *out); /* 0 = ok */
	void *preset_ctx;
	int preset_idx;        /* last loaded preset, -1 = working config not from a preset */
	int preset_pending;    /* target while the fade-out runs, -1 none */
	uint32_t preset_apply_at, preset_flash_until, preset_bar_until;
	float preset_bpm;      /* tempo of the last loaded preset (the app forwards it to sync/protocol) */
	int preset_keep_master; /* 1: loading a preset keeps the current master volume (VOL+/-
	                         * is a device setting, not part of a preset); 0: preset's value */

	ctl_event_t ev[CTL_EVENT_CAP];
	uint8_t ev_head, ev_count;
	uint32_t ev_dropped;
} controller_t;

void controller_init(controller_t *c, engine_t *e);
/* Call every ~8 ms. buttons = raw bitmask, fader[i] in 0..1. */
void controller_tick(controller_t *c, uint32_t now_ms, uint16_t buttons, const float fader[4]);
/* Re-arm soft takeover after the state was changed from elsewhere (companion, preset load). */
void controller_resync(controller_t *c);
/* Install the preset list. count 0 disables FN + rocker. */
void controller_set_presets(controller_t *c, int count, int (*fill)(void *ctx, int idx, store_data_t *out), void *ctx);
#define PRESET_FADE_MS 25u
/* preset loaded (owner request, rc4): the four PLAY-side LEDs flash rapidly (7 flashes at
 * 10 Hz, all four together, 50 ms on / 50 ms off) for PRESET_FLASH_MS, then the position bar
 * for 1.4 s. The refused pattern (alternating pairs, 80 ms) stays distinct. */
#define PRESET_FLASH_MS 700u
#define PRESET_FLASH_HALF_MS 50u
#define PRESET_BAR_MS (PRESET_FLASH_MS + 1400u)
/* Output level changed by VOL+ and VOL- held together: the four PLAY-side LEDs flash like a
 * preset load (7 flashes in OUT_LEVEL_FLASH_MS), then a bar shows the new level by loudness
 * (Headphones 1 LED, Loud 2, Line out 3) until OUT_LEVEL_BAR_MS. */
#define OUT_LEVEL_FLASH_MS 700u
#define OUT_LEVEL_FLASH_HALF_MS 50u
#define OUT_LEVEL_BAR_MS (OUT_LEVEL_FLASH_MS + 1400u)
void controller_show_out_level(controller_t *c, uint32_t now_ms, int mode);
/* Pop the oldest device-originated event; returns 0 if none. */
int controller_pop_event(controller_t *c, ctl_event_t *out);
void controller_leds(const controller_t *c, uint32_t now_ms, led_frame_t *out);
/* 0..4: track LEDs lit (left to right) while PLAY is held alone toward the DAC mode switch. */
int controller_playhold_count(const controller_t *c, uint32_t now_ms);
/* 0..8: LEDs lit by the power-off fill while FN is held alone: one more every 0.5 s, the four
 * PLAY-side LEDs first, then T1..T4 (the 8th at 4.0 s = power off). 0 = not counting. */
int controller_poweroff_countdown(const controller_t *c, uint32_t now_ms);
/* Draw a fill of n (0..8) LEDs into a frame (used for power off and power on). */
void controller_fill_leds(int n, led_frame_t *out);

/* VOL+/VOL-: 2 dB per press on the engine's -60..0 dB master taper (controls/volume.h). */
#define MASTER_STEPS VOL_STEPS
#define VOL_SHOW_MS 1200u

#endif

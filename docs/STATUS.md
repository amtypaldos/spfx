# SP-1 FX — status, test results, known issues

Evidence key: **[HW]** observed on the owner's SP-1 (owner-run; see the hardware log). **[HOST]** verified by automated tests on a development Mac. **[SRC]** from upstream source/docs or our own build output. **[UNTESTED]** built but never run. **[TODO]** not started. **[HW, owner report]** is the owner's summary by chat, with no console log or itemised results recorded.

## 2026.12.03: DAC mode (branch `dac-mode`, pre-release) [HOST]; not run on hardware

Hold PLAY 3 s: effects off, faders = 4-band EQ (`firmware/dsp/eq.c`), PLAY tap compares. With the EQ flat the soft
limiter is skipped and the host test shows bit-exact samples at unity gains; on the device the trim, codec mixer and
volume still apply. EQ values are saved in a journal extension; the mode is not. The companion has a DAC mode card (protocol: SET_DAC, SET_EQ, caps bit DAC). CPU cost not measured. Test steps: `docs/BRINGUP_SP1FX.md`.

**Current state (2026-12-01):** the next release is `2026.12.02` (renamed from 2026.12.01, which was never tagged): 2026.11.25.2 plus engine CPU savings,
effects at wet 0 stop running, the device announcing a build id, the overload guard at 95 %, the save gate, new effect defaults and the four-filter family. Owner report (2026-12-01, by chat) on the build before the version bump:
"looks like it's working as expected" [HW, owner report]; no console log yet. The newest published release is `v2026.11.25.2` (adds the VOL+/VOL- hold for the jack level). Owner report
(2026-12-01, by chat): "this works REALLY WELL now" on `sp1fx-2026.11.25.2` [HW, owner report]: no console log, nothing itemised,
and it is not stated whether the jack-level hold itself was exercised. The earlier owner report is for `v2026.11.25`: the integrated
firmware (that image) and the companion work decently well, with some minor bugs that are not yet itemised
[HW, owner report]. Not covered by that report and unchanged: sync with external gear (not separately confirmed),
image B (USB audio return to host, a separate bring-up image), Windows (expected not to work), and every calculated or
uncalibrated value (jack levels, battery %, declared effect CPU costs).

Second EQ design (replaces the first, which ducked the signal for every boost): fixed 12 dB digital headroom with the
headphone codec raised to match (Headphones only, never above the Loud codec level; ordered so a transition is never
louder), bass shelf 120 Hz +/-12 dB, 400 Hz and 3 kHz peaks, 7 kHz shelf, and faders that act on the first movement.
Worst case: +12 dB over the normal Headphones maximum, with master at full and a full boost (calculated). Host tests
only; owner report on the first design: bass did nothing in Loud mode.

## Overload guard limit 85 % -> 95 %, and saves wait for a calm moment

`OVERLOAD_LIMIT_PCT` in `firmware/app/zephyr_sp1fx/src/main.c` (was a hard-coded 85). The guard still judges the MEAN over 32-block windows,
3 windows in a row (about 128 ms), or 2 windows over 9/8 of the limit (now about 107 %); recovery needs the mean under 80 % of the limit
(now 76 %). Why: with the old limit the unshed Filter, Bitcrusher, Flanger and Reverb chain (78-79 % of block time, window peaks to 86.6 %)
was shed at a 86.3 % window [HW, from the logs], and the owner saw the chain run at about 110 % without trouble [HW, owner report].

**Test on the owner's unit (build `sp1fx-2026.12.01+95d3e77`, preset Dub Station: Saturation, Filter, Delay, Reverb), 112 s capture [HW]:**
the guard shed the Reverb once at a 99.2 % window and recovered it itself after 11 s; after that the guard window mean stayed at 79-83 %
with the worst window at 90.4 % and no further sheds; `under=0`, no STALL/CRASH, no reboot. Owner: "totally fine", no audible problem reported.
The console line reads `limit=95%`.

**A save at high load drops audio [HW, one event].** At 63.3 s a settings save ("took 307 ms in steps", after two VOL- presses) coincided
with a 207 % block and a jump of the USB overrun counter from 2686 to 5139 (about 2,450 frames, roughly 50 ms of audio) with the USB ring
full. Cause inferred from the timing, not proven: a flash write stalls the CPU. The old rule let a save start at up to 85 % load.
Fix [HOST, NOT RUN ON HARDWARE]: `save_load_gate` (`firmware/app/app_logic.c`): a save starts at once only when the guard window mean is
at or below `STORE_CALM_PCT` (70 %); between 70 and 85 % it waits up to `SAVE_LOAD_DEFER_MS` (20 s) for a calm moment and then goes ahead,
so a chain that never calms still saves; above 85 % it never starts (as before). The spike counter `spk>85` keeps 85 %. Expect a save to
come up to 20 s later than before under heavy load; power-off and the companion's SAVE_NOW still save at once. Check next: `ovr=` should not
jump at a save.

## Effect default parameters made audible (branch `effect-defaults`, unreleased) [HOST] -- NOT RUN ON HARDWARE

Owner feedback: the defaults were "super conservative" and several effects "do nothing unless the settings are adjusted".
Only the `def` values of the descriptors changed (`firmware/dsp/effects/*.c`) and the same values in `companion/data/fx_table.json`
(the companion's fallback table, the mock device, and the source of `tests/golden_frames.h`, which was regenerated with
`node tests/gen_golden.mjs`: it carries the FX_DESC defaults and nothing else changed in it). No algorithm, param count/order/range,
memory, declared `cpu_cycles` or engine default (slot wet stays 0.5, master 0.75, all slots bypassed at boot) changed. Factory presets
store normalised values, so they are unaffected (`presets/gen_presets_h.mjs` output is byte-identical).

**Saved settings:** defaults only apply where nothing is stored: a fresh device, FACTORY_RESET, safe boot, or an effect/slot the stored record
did not know. A stored configuration keeps its remembered per-slot, per-effect parameters (`store_decode`), so an existing device only hears the
new defaults after FACTORY_RESET; the companion's "reset slot parameters" button uses the table defaults as well. No migration (none is trivial, and
overwriting a user's settings is worse than keeping an old default).

Evidence: [HOST] offline render of a 4 s stereo test signal (kick every 0.5 s, snare, hats, sustained 110 Hz saw, peak ~0.9, rms about -13 dBFS)
through each effect's `process()` at its defaults, then mixed as the engine mixes it at the default wet 0.5 (crossfade: `dry*(1-w)+fx*w`;
send: `dry+fx*w`). Harness and numbers are scratch tools (not committed); it is a model of what the DSP does, not a listening test.
Columns: **resid** = rms of (mix - dry) relative to dry, dB (0 = the effect changes as much as the whole signal; below about -15 dB the change is small);
**level** = rms change of the wet-0.5 mix; **hi** = change of energy above 2 kHz (2-8 kHz / above 8 kHz); **dyn** = kick-window vs gap level change.

| effect | param | before | after |
|---|---|---|---|
| Filter (low-pass default) | Cutoff / Resonance / Drive / Type | 1500 Hz / 40 % / 0 % / Low-pass | 900 Hz / 50 % / 0 % / Low-pass |
| Chorus | Rate / Depth / Feedback / Stereo width | 0.8 Hz / 50 % / 0 % / 70 % | 1.0 Hz / 65 % / 10 % / 80 % |
| Delay | Time / Feedback / Damping / Stereo width | 250 ms / 40 % / 40 % / 50 % | 375 ms (dotted 8th at 120 BPM) / 50 % / 45 % / 60 % |
| Reverb | Decay / Size / Damping / Pre-delay | 2.5 s / 50 % / 50 % / 15 ms | 3.5 s / 65 % / 45 % / 20 ms |
| Saturation | Drive / Tone / Bias / Output gain | 35 % / 70 % / 0 / 0 dB | 55 % / 65 % / 0 / -5 dB |
| Flanger | Rate / Depth / Feedback / Base delay | 0.25 Hz / 70 % / 50 % / 1.5 ms | 0.3 Hz / 85 % / 60 % / 2.0 ms |
| Bitcrusher | Bit depth / Sample rate / Tone / Output gain | 8 bit / 12000 Hz / 70 % / 0 dB | 5 bit / 6000 Hz / 75 % / 0 dB |
| Tremolo | Rate / Depth / Waveform / Stereo phase | 4.5 Hz / 60 % / Sine / 0 | 5.0 Hz / 90 % / Sine / 0 |
| Compressor | Threshold / Ratio / Attack / Release | -18 dB / 4:1 / 8 ms / 160 ms | -24 dB / 6:1 / 5 ms / 150 ms |
| Tape wobble | Wow / Flutter / Rate / Noise | 35 % / 25 % / 0.6 Hz / 15 % | 60 % / 35 % / 0.8 Hz / 20 % |

| effect | what the render showed (before -> after, wet 0.5) | verdict |
|---|---|---|
| Bitcrusher | resid -17.0 -> -15.2 dB (full wet -11.0 -> -8.6 dB); 8 bit / 12 kHz left 2-8 kHz at -1.3 dB: almost inaudible | worst offender; now 5 bit, 6 kHz: audible grit, level unchanged |
| Saturation | level **+2.2 dB louder** (full wet +4.1 dB) -> -0.05 dB (+0.3 dB); resid -9.2 -> -13.1 dB, crest -3.8 -> -3.6 dB, dyn -1.7 -> -3.3 dB | was a loudness boost, not a character; more drive, output trimmed so it is level neutral |
| Compressor | dyn -2.8 -> -3.4 dB; level **+0.5 dB** (full +1.1 dB) -> -0.65 dB (-1.1 dB) | gentle before and slightly louder (the auto makeup is `-0.5*thr*(1-1/ratio)` and also lifts everything below the threshold); now more gain reduction and quieter. Peaks still exceed the input peak by up to ~2 dB for fast transients (algorithm, not changed) |
| Tremolo | resid -14.1 -> -11.0 dB; level -1.5 -> -2.2 dB | wet 0.5 crossfade halves the depth, so depth 60 % was a 30 % wobble; level is lower, never higher |
| Filter | 2-8 kHz -7.2 -> -6.6 dB, resid -16.3 -> -14.9 dB | already audible; small change (lower cutoff, a little more resonance) |
| Chorus | modulation +-3.0 ms at 0.8 Hz = peak pitch deviation 26 cents -> +-3.9 ms at 1.0 Hz = 42 cents (computed from the source formulas, not measured) | already audible; more movement and width |
| Flanger | sweep +-0.95 ms -> +-1.5 ms; level +2.85 -> +2.87 dB at full wet (resonance), mix -0.2 -> -0.7 dB | already audible; deeper comb sweep |
| Tape wobble | wow+flutter peak pitch deviation 8 + 6 = 14 cents -> 18 + 11 = 29 cents (computed); noise -64 dBFS at 20 % | already audible, now more tape-like |
| Delay | echo spacing 250 -> 375 ms, mix level -0.10 -> +0.46 dB; dyn -2.0 -> -3.2 dB | already audible; slightly more repeats (a send effect adds signal by design) |
| Reverb | mix level +1.5 -> +0.6 dB, resid -5.7 -> -6.0 dB | already audible; longer, bigger tail, quieter overall |

Worst offenders (settings that did almost nothing at wet 0.5): Bitcrusher, Compressor, Tremolo, Filter; Saturation was mostly a level change.
No default raises the output level at the default wet: every level figure above is lower or within +0.5 dB (send effects Delay +0.46 dB, by design).

Checks: `make clean && make` 0 warnings; `make test` ALL TEST BINARIES PASSED (only `tests/golden_frames.h` regenerated, because it hard-codes the
table defaults from `companion/data/fx_table.json`); `node --test companion/tests/*.test.mjs` 64/64; firmware build and `check_image` below.

## Filter split: Low-pass, High-pass, Band-pass, Notch as four effects (branch `effect-defaults`, unreleased) [HOST] -- NOT RUN ON HARDWARE

Owner request: dedicated filters with their own audible defaults instead of one multimode Filter; after review "still leave band pass and notch, people may want that".
Design and compatibility rules: `docs/PROTOCOL.md` ("Filter split"), `docs/ADR-003-storage.md` (addendum). Summary:
- Effect id 1 is now **Low-pass**; **High-pass** (11), **Band-pass** (12) and **Notch** (13) are appended (`fx_count` 11 -> 14, ids never move). All four: Cutoff, Resonance, Drive,
  Output gain (-12..0 dB, default 0 dB, a trim that can only lower the level); the Type parameter is gone. One DSP core (`firmware/dsp/effects/filter.c`); the gain is folded into the
  three output coefficients (no per-sample cost). Band-pass = k*v1 (unity at the centre), notch = v0 - k*v1.
- Defaults (cutoff / resonance), host render of the effect, sine tones at -15 dBFS, gain in dB at 60/125/250/500/700/1k/1.4k/2k/4k/8k/12k Hz (simulated by compiled firmware code on the
  host, not heard on hardware):
  Low-pass 900/50: 0.0 0.1 0.5 1.8 3.0 1.2 -5.4 -12.7 -26.0 -39.6 -49.1; High-pass 250/35: -24.5 -11.0 0.4 1.0 0.6 0.3 0.1 0.1 0.0 0.0 0.0;
  Band-pass 1000/70: -30.5 -24.1 -17.7 -10.1 -5.0 0.0 -4.7 -10.1 -17.9 -24.9 -29.8 (unity at the centre, -10 dB an octave away, never louder than the input);
  Notch 1000/40: -0.0 -0.1 -0.2 -1.3 -3.9 -76.5 -4.3 -1.3 -0.2 -0.0 -0.0 (deep hole at 1 kHz, about 1.5 octaves wide at -1 dB, flat elsewhere, never louder than the input).
- **Saved settings are kept, losslessly.** A stored record with `fx_count` < 12 (the original multimode Filter) is migrated in `store_decode`: remembered Cutoff/Resonance/Drive of the old Filter are
  copied to ids 11, 12 and 13, all four Output gains are set to 0 dB, and a slot that was Filter becomes Low-pass / High-pass / Band-pass / Notch (ids 1 / 11 / 12 / 13) by its Type. The
  migrated form is written at the next normal save. A record with `fx_count` 12 (an intermediate, never released build with only Low-pass and High-pass) is read as written, not migrated.
  A record that does not validate (CRC, length, `fx_count` 0 or too large) is rejected and the device starts from factory defaults, as before. Rolling back to firmware from before the
  split reads id 1 parameter 3 (a gain: 0 dB = 1.0) as a Type (Notch) and slots using ids 11..13 as None: not a supported path.
- **Companion:** `companion/data/fx_table.json` has 14 entries; preset keys `low_pass`, `high_pass`, `band_pass`, `notch`; the importer converts legacy `"filter"` presets by Type to the matching
  effect (parameter 3 becomes 1.0 = 0 dB; a device table that only has Low-pass/High-pass gets a Low-pass with a warning for Band-pass/Notch). A device table builds from GET_FX, so a
  companion with an older device cannot use presets with the new keys ("unknown effect"); companion and firmware are released together (no `caps` bit). An older companion with new firmware
  builds its table from the device; its `"filter"` library entries would be applied as the Low-pass with the old Type value as the output gain (a cut of at most 12 dB).
  Factory presets (firmware and companion) use `low_pass` with 0 dB. FN + rocker cycle order: None, Low-pass, ... Tape wobble, High-pass, Band-pass, Notch, (None): Band-pass and Notch are last.
- **What the owner will see after flashing:** saved slots that held a Filter keep their sound and type (low/high/band/notch); the fourth fader of a filter slot is now Output gain (a trim, at 0 dB after
  migration), not Type; three new entries at the end of the effect cycle. Factory presets sound the same.
- Simulated cost (`tools/fxprof_emu`, an instruction-count MODEL, not a measurement; simulated earlier for the two-effect split; fxprof_emu not re-run here (unicorn not installed), so no number for for Band-pass/Notch Band-pass and Notch, which use the identical loop with
  different constants). Low-pass/High-pass within +1 cycle (+0.4 %) of the old Filter. Declared `cpu_cycles` 130 for all four, memory 0.
- Tests (host): `test_lowpass_highpass_split`, `test_bandpass_notch` (descriptors and defaults, band-pass unity at the centre and narrower at resonance 100 %, notch depth > 70 dB and flat away from it,
  gain trim, 100 % resonance + drive stable), `test_filter_split_migration` (all four Types, journal round trip) and `test_fx_count_odd_records` (storage), golden protocol frames regenerated for
  14 effects and a STATE of 480 bytes, companion tests for the table, the mock device and the legacy preset conversion.

## 2026.12.02 (as 2026.12.01 during development): effects at wet 0 stop running, engine CPU savings, build id [HOST]; owner: works as expected [HW, owner report]

Source: `firmware/dsp/engine.c` `process_chunk` (`WET_SILENT`, `SILENT_RAMP_MS`). Before, a slot whose fader (wet) was at 0 still ran
fully (same CPU, output times 0) and the overload guard could shed slots nobody could hear. Now a slot with wet below 0.002 is treated
like a bypassed one for the tail/skip logic, in both mix modes (insert and send):
- The wet level ramps to 0 with the existing mix ramp. The tail countdown is capped to 100 ms (12 time constants of the 8 ms ramp),
  so long reverb/delay tails are not kept running for nothing: at wet 0 they could not be heard.
- Then the effect is reset and skipped (no CPU), exactly as after a bypass.
- Raising the fader again (>= 0.002) re-activates it: it **restarts from its reset state** and fades in from silence, like a bypass
  toggle. Behaviour note: an effect at wet 0 for more than ~100 ms loses its internal state (delay/reverb contents, LFO phase).
  One-block dips of the fader to 0 do not reset it.
- Overload guard: a skipped slot has `active == 0`, so it is never chosen as the "most expensive running slot" and not shed.
- Unchanged: descriptors, protocol, LEDs and companion (effect still shows as on), bypass, global bypass, forced bypass, shed fade,
  the fully-wet in-place fast path.
- Tests (host, simulated engine): `test_zero_wet_insert_stops`, `test_zero_wet_send_stops`, `test_zero_wet_noise_no_thrash`,
  `test_zero_wet_not_shed` in `tests/test_engine.c`; they fail with the threshold set to 0. Firmware builds, check_image PASS.
  No hardware run, no measured CPU saving.

## 2026.11.25.2 (newest) -- run on hardware, owner report only

Owner report 2026-12-01: works "really well" [HW, owner report]; no console log, not itemised. Items below marked [HOST] were not individually confirmed on hardware.

`sp1fx-2026.11.25.2.bin`, SHA-256 `82eda0052c157e5242497d4d62065a6aaa6c6ab2c4c27f7059dc112e969ad0b8`,
154,364 B, check PASS, reproducible, 0 warnings; host suites pass, companion 63/63.

= 2026.11.25 plus (owner request):
- **Jack level from the buttons** [HOST]: hold VOL+ and VOL- together for 3 s to step the headphone-jack level
  Headphones -> Loud -> Line out -> Headphones. The four PLAY-side LEDs flash (7 flashes, 0.7 s, like a preset load),
  then show the level for 1.4 s: 1 LED Headphones, 2 Loud, 3 Line out. One step per hold. While both are held the
  volume does not repeat, and the two single presses cancel out (except at the ends of the range, where one of them
  has no effect: at 0 dB the result is 2 dB quieter).
  - Hearing safety unchanged: every boot still starts at Headphones; a louder level lowers the master by the
    difference (15 or 36 dB) first, as for the companion.
  - Only with something plugged into the jack. On the speaker the level has no effect (and plugging in returns to
    Headphones), so the hold is refused with the alternating-pairs pattern.
- **Companion follows device-side level changes** [HOST]: the device sends EVENT SET_MASTER then EVENT
  SET_OUTPUT_MODE after the hold and after the jack-plug return to Headphones (before, the companion's level menu
  stayed stale after a jack plug-in until the next GET_STATE). Spec: `docs/PROTOCOL.md`.
- Guide image updated (Volume and Jacks cards, LED meanings).

## 2026.11.25 -- works decently well, some minor bugs [HW, owner report]

`sp1fx-2026.11.25.bin`, SHA-256 `74656b23c8982a4955c55b2e6af9d747599f4f46358577a39c6f57ab11fa0214`,
153,644 B, check PASS, reproducible, 0 warnings; host suites pass, companion 62/62.

**Owner report (by chat, 2026-11-25) [HW, owner report]:** "Everything has been tested and it's a little buggy but
works decently well." Earlier the same day, about the companion: "This has been tested and works on a real SP1".
The owner did not name the image; it is recorded here as the latest one, `sp1fx-2026.11.25.bin`. The bugs are not
itemised yet, and no console log is recorded. Not covered: sync with external gear (owner reports
everything tested; sync with external gear not separately confirmed), latency (not measured), the calculated jack
levels and the uncalibrated battery %.

**Version scheme change:** from this image on, releases are named by date, `YYYY.MM.DD` (`.2`, `.3` for a
second or third release on the same day). The firmware string is `sp1fx-2026.11.25`, the git tag `v2026.11.25`.
Releases are published as GitHub releases with these assets: `.bin`, `.elf`, the companion zip, `BINARY_NOTICES.md`
and `SHA256SUMS`. Untested releases are marked as GitHub pre-releases. `v1-rc1`..`v1-rc6` are the earlier names.

= rc6 plus:
- **Feature list in HELLO_RSP** (`caps u32`, `docs/PROTOCOL.md`) [HOST]. This image declares SYNC, OUT_LINE,
  OUT_LOUD, BATTERY, SAVE and POWER_FLAGS. SET_OUTPUT_MODE refuses a mode whose bit is clear (no change here,
  since both are declared).
- **Companion** [HOST, headless Chrome with a reduced-feature demo device]:
  - grays out controls the firmware doesn't declare, with a "needs newer firmware" note;
  - ignores unknown trailing bytes from the device, so later firmware no longer breaks it;
  - with rc6 (no caps field), it assumes the rc6 feature set [HOST]. The companion has since been used with a
    real SP-1 [HW, owner report]; the rc6 fallback was not separately confirmed on hardware.
- **Build:** `-ffile-prefix-map` / assembler `--debug-prefix-map` keep build-machine paths out of the ELF
  (0 left, from ~1,275 in rc6). No change to the audio path or controls.

## v1-rc6 (2026-11-24) -- superseded by 2026.11.25 (not run on hardware)

`sp1fx-v1-rc6.bin`, SHA-256 `daabe9b3961c0b30d38230891b71ae7db819ff83cb3924093f0fa181b2a51597`,
153,592 B, check PASS, reproducible, 0 warnings; host suites pass, companion 56/56.
rc5 on hardware [HW, owner]: everything worked, including the charge standby pulse/steady display.
rc6 = rc5 plus:
- Battery fuel gauge in the charge standby: 1-8 LEDs, top one pulsing while charging, steady
  when done.
- No charging LED while running (rc3-rc5's PLAY-LED-4 blip removed).
- Battery % in the console and in the companion: METERS trailing byte; older companions reject
  it, the companion in this commit accepts it with or without.
- Conversion is CALCULATED/UNCALIBRATED [HOST tests]:
  - divider 2.0, assumed from Tape Looper's 2380 = 4.21 V anchor;
  - Li-ion table 3.30-4.20 V;
  - -0.1 V and a 95 % cap while charging;
  - ~2 s smoothing, 3 % hysteresis, 2 s updates;
  - load sag not corrected.

## v1-rc5 (2026-11-24) -- superseded by rc6 (worked on hardware)

`sp1fx-v1-rc5.bin`, SHA-256 `bfaa973eb2369d935b79d19ca02750296f270988166d5e83c4052dc3954810db`,
152,584 B, check PASS, reproducible, 0 warnings; host suites pass, companion 56/56.

= rc4 plus (owner feedback on line out):
- Three jack levels: Headphones / Loud (+15 dB) / Line out (+36 dB). SET_OUTPUT_MODE value 2
  = Loud; 0 and 1 keep their meaning. Levels are CALCULATED, not measured [HOST policy].
- Every start is at Headphones (`CONFIG_SP1FX_LINEOUT_RESTORE=n`).
- Going louder lowers the master by the difference (tested for every pair of levels over the
  whole VOL grid).
- A jack plug-in at Loud/Line out returns to Headphones [UNTESTED; uses the tip-sense read
  already polled].
- Soft feedback saturation (`fx_fbsat`) in delay and chorus/flanger: linear to full scale,
  smooth knee to 1.9 [HOST: identity below 1, monotonic, bounded; hot input at max feedback
  never pins the +-2 rail].

## v1-rc4 (2026-11-24) -- superseded by rc5 (not run)

`sp1fx-v1-rc4.bin`, SHA-256 `ae95d5caef17b36613dce3104ee03047a6ac381dcb0b4d5d79fd44511365ffbe`,
151,504 B, check PASS, reproducible, 0 warnings; host: 12 suites pass, companion 56/56.

**rc3 on hardware [HW, owner-run, console read live by the lead]:**
- The register-level SAADC scanner works (ticks=38676 scans=38675, adc_to=0); all buttons,
  faders, PLAY and VOL work; FN + FWD presets work; no resets.
- Two **control-loop starvation near-misses**:
  - 2.1 s with stage flash_w;
  - 4.9 s with stage diag, i.e. formatting the diag block under starvation.
  - Saves took up to 1.8 s.
- CPU [HW]: total ~99 % (audio thread 77 %, USB threads usbd + udc_nrfx ~21 %, main 0.4 %,
  idle < 1 %). Engine 66-81 % vs 46 % for Boom Bap on the profiling image. The engine figure
  includes interrupt and USB-thread pre-emption during engine_process, so it is not a clean
  DSP number.
- The guard (engine cycles only) did not act.

**rc4 changes:**
- Guard on total block time; starvation shed from the audio thread (control loop 0.5 s
  late and < 5 % idle) [HOST engine part].
- Saves stepped at 32 B/tick, never under high load [HOST].
- Event-based saving (owner decision) [HOST]: preset switch, edit/effect changes and the
  companion's settings save 1.5 s after the last event; tweaks only at the next event, at
  power off, SAVE_NOW, or after 120 s; nothing at boot. Trade-off documented in
  BRINGUP_SP1FX.md.
- Diagnostics off by default ('d'/'i' keys), one line per tick, effect names and per-thread
  shares [UNTESTED].
- Headphone-jack **Line out** mode [HOST policy/protocol/storage; levels CALCULATED, not
  measured]: mixer 0 dB + trim 0 dB = +36 dB over headphones, ~1.0 Vrms at 0 dBFS (from
  Cirrus' 35 mW / 30 ohm). Master drops 36 dB on the switch. New SET_OUTPUT_MODE (0x1A),
  STATE trailing out_mode byte (companion updated; older companions reject it), journal
  extension byte (older records read as headphones).
- Preset LEDs: 7 rapid flashes then the bar [HOST].

**Load analysis, open:**
- The USB threads' 21 % with only audio streaming is large. Zephyr device_next handles every
  1 ms frame (SOF, ISO OUT, explicit feedback IN) through two threads plus buffer
  allocations; the size-optimised libc memcpy inside the stack is a suspect. Not measured
  per event.
- The integrated image's per-block overhead (whole block minus engine) is visible as blk% vs
  cpu%.
- Next: profile the USB path, and if the heavy presets stay above ~70 % total, a "lite"
  reverb/delay mode (owner accepts grit). Not done in rc4.

## v1-rc3 (2026-11-24) -- superseded by rc4 (ran on hardware, starvation near-misses)

`sp1fx-v1-rc3.bin`, SHA-256 `ec36e3befc937ab229822cc036d2e7788865134261af7d61a5631c06f3fa7199`,
149,612 B, check PASS, reproducible, 0 warnings, all host tests pass. (An interim rc3 build with
a 3 s hold, 57cbe11b..., was never handed over and is replaced.) Details/test: docs/BRINGUP_SP1FX.md.

**rc2 on hardware [HW, owner-run, console read live by the lead]:**
- Ran steadily: `stalls=0`, no CRASH/STALL; threads: audio 60 %, USB/other 21 %, main 1.4 %,
  idle 17 %.
- The owner's "crash" was the 1.5 s FN-hold power off firing during FN + rocker.
- **Controls dead for whole boots**: no control events after `adc_to=1`.
  - Cause in our code [SRC]: rc2's async SAADC read never restarted a scan that did not
    complete.
  - Why the SAADC lost a conversion is not known. It is consistent with rc1's blocking
    `adc_read` hangs.
- Overload guard shed slots 0, 1, 3 after one 114 % window and stayed latched (effects
  silent).
- Heavy saved state: engine 48 % average, whole block 73 % average, window max 94-114 %.

**rc3 changes:**
- Register-level, interrupt-free, self-restarting SAADC scanner that cleans up the
  bootloader's SAADC/PPI state [HOST state machine; driver UNTESTED]. Plus `B` button lines
  and a 2 s `ctl` line (alive counters, scan age, raw ladders/faders, FN/gesture state)
  [UNTESTED].
- FN power on/off = 4 s hold with an 8-LED fill (0.5 s per LED, PLAY-side then T1-T4, nothing
  before 0.5 s). Any other button in the same FN press cancels it (rc2: VOL did not;
  FN-then-rocker only from the rocker press) [HOST].
- Power on is implemented in the app after the bootloader hands over (Tape Looper's
  charge-standby design, MIT, shipped on this hardware). FN or USB wake goes to standby,
  watchdog/crash recovery and power-on start at once [HOST decision logic; UNTESTED on
  hardware, in particular whether the TE bootloader preserves RESETREAS OFF/VBUS (it preserved
  DOG in rc1/rc2)].
- Charger [SRC]: /CE P0.21 now driven low (charging enabled; earlier images never touched it),
  /CHG P0.22 and /PGOOD P0.24 read; battery divider AIN4 P0.28 scanned (`batt_raw=`,
  uncalibrated). USB into an off unit: no start, charge pulse on one LED. Power off while
  plugged: soft reset into the charge display. Charging while running: dim blip on PLAY LED 4,
  `info`, companion METERS flags [UNTESTED].
- Overload guard [HOST]:
  - judges engine cycles, not whole-block time (USB/other overhead averaged ~25 % on the
    device);
  - the safety net needs 2 windows over 9/8 in a row;
  - blocks during flash writes are skipped;
  - auto-recovery after ~10 s calm, one slot at a time, back-off x2 per repeat (max x16);
  - shed slots blink at 1 Hz;
  - METERS flags carry the shed mask / forced bypass / USB power / charging (spec updated,
    companion shows them);
  - `D` line shows `win_max_period=`.
- First boot without saved settings is already pass-through (all slots bypassed, not
  processed), so no change there; the heavy state was the owner's saved configuration [SRC].

## v1-rc2 (2026-11-24): rc1 watchdog-reset fixes

`sp1fx-v1-rc2.bin`, SHA-256 `3ccf3c8ed9fee5de1276e1f26034cd33dd52f893120aa0c6eee27654a2a8f250`,
152,636 B, `check_image.py` PASS, reproducible, 0 warnings. Test plan: top of `docs/BRINGUP_SP1FX.md`.

**rc1 hardware result [HW, owner-run, console read by the lead]:** watchdog resets (rr=2), dozens
in a row, every ~6-20 s, with and without the companion, often after effect/preset changes.
Crash records at the watchdog moment: thread `idle` (pc 0x31700 = WFI in `cpu_idle`) in most,
`usbd` (`k_event_wait`) and `udc_nrfx` (`z_pend_curr`) in others [SRC: addr2line on a
byte-identical rebuild of rc1]. Settings were written on nearly every boot (seq 41..48),
127-195 ms per record; one boot showed an erase of 87 ms that completed.

**Analysis [SRC, hypotheses ranked; none proven]:**
1. All threads blocked at the watchdog moment => the control thread (only watchdog feeder) was
   waiting for something that never came, not starved (starve=0, idle running). Its only
   unbounded wait in rc1 was the SAADC `adc_read` (Zephyr `adc_context`: semaphore,
   `K_FOREVER`), 2x every 8 ms. Every other wait there is bounded (I2C 500 ms timeout, flash,
   sleeps, duck waits); there is no wait on the audio thread (`engine_config_settled` is only
   polled). => rc2 reads the SAADC asynchronously with a 100 ms timeout. **Leading hypothesis.**
   Why the SAADC interrupt would go missing with USB audio + flash writes running is not
   known.
2. Flash activity coinciding with the hangs: rc1 wrote a record on every boot (fader pickup
   counted as a change; bug, fixed in `controller.c`, host-tested) and could erase with USB
   running (87 ms CPU stall). => rc2: no boot write, dedup, >= 30 s between saves, no erase
   with VBUS present.
3. USB stack as a whole (owner's suspicion): no livelock found in Zephyr's CDC ACM / our
   callbacks by inspection; the CDC TX path never waits (now the host-tested queue). The
   crash records do not show a USB thread hogging the CPU. Not excluded: the rc2 stall
   watcher records per-thread CPU shares, SOF rate and USB frame rate.
4. A loaded config replayed at every boot: config is sanitised and admission-checked by the
   engine at load (unchanged); rc2 adds a crash-loop breaker (2 early crashes in a row ->
   factory defaults, journal neither loaded nor written).
Host simulation [HOST]: preset changes + effect cycling + VOL + debounced saves for 10 min with
the audio thread stopped: every control step returns, no erase is chosen, 16 records then
saves wait. Stalled/slow USB host [HOST]: the TX queue never waits, drops whole frames only,
the companion's connect burst (HELLO, 11 FX_DESC, STATE, SUBSCRIBE) fits the 4 KB queue with
no host reading at all; reconnect starts in text mode and switches again with a separator.

## v1-rc1: integrated firmware (2026-11-24) -- superseded by rc2 (resets on hardware)

`firmware/app/zephyr_sp1fx` -> `flash-ready/sp1fx-v1-rc1.bin`, SHA-256
`cf09092a75e575f643c869b8b7a8155f9b28ece42a70d8151b789c67bd20a9a8`, 144,864 B at 0x20000,
RAM 205,240 B of 256 KiB, `check_image.py` PASS (incl. `--reserve 0xFD000:0xFF000`), two clean
builds byte-identical, 0 compiler warnings. [SRC] Owner test plan: `docs/BRINGUP_SP1FX.md`.

| Part | Where it comes from | Evidence |
|---|---|---|
| USB audio in (UAC2 explicit feedback) -> engine -> I2S, codecs, headphone switch, crash dump, starvation guard | zephyr_usbaudio image A v3, same code | the v3 image [HW]; this image [UNTESTED] |
| Buttons, faders, gestures, soft takeover, LED renderer, FN + rocker presets | zephyr_controls + controller.c | the controls image [HW]; in this image (with audio running) [UNTESTED] |
| VOL+/VOL-: 2 dB per press on the -60..0 dB master taper, volume bar on the PLAY-side LEDs, saved; output trim now -6 dB (was -12) | new `controls/volume.c`, controller | [HOST] (step grid, dB mapping vs the engine's actual gain, repeat, LED bar, protocol event bytes); loudness [UNTESTED] |
| Device preset list = the six factory presets, **one Clean**; a preset load keeps the volume | controller (`preset_keep_master`) | [HOST] |
| Overload guard: mean over 32-block windows, 3 windows over 85 % (~128 ms) or one over ~96 % | `engine_overload_feed` | [HOST] (the hardware Ambient pattern never acts in 20,000 blocks); [UNTESTED] on the device |
| Companion protocol on the CDC ACM port; text diag until the first valid frame, then binary only (one 0x00 separator), back to text when the port closes | protocol.c + `app/app_logic.c` | protocol [HOST] (unchanged, golden frames vs the JS); mode switch [HOST]; over real USB: companion works [HW, owner report 2026-11-25] |
| Settings journal in 0xFD000-0xFEFFF; chunked writes; erases only while quiet (pre-erase of the spare page), at power off or SAVE_NOW, always ducked | config_store.c (+ spare pre-erase API), app_logic.c | [HOST] (power loss, pre-erase, 2 h simulated session: 0 erases while audible); Zephyr erase is one blocking NVMC op [SRC]; timing on the device [UNTESTED] |
| Sync jack (MIDI clock + PO), clocked by rendered audio frames, **default off**, pins/timer untouched until switched on, on/off saved | sync_hw.c (+ run/stop), sync_out.c | scheduler [HOST]; driver serial log [HW] in the sync image; with gear and in this image [UNTESTED] |
| Diagnostics: engine vs whole-block cycles, pre-emption overhead, per-thread CPU share (runtime stats), store/sync/console counters | main.c | [UNTESTED] |

CPU estimate with the controls running [estimate, unmeasured]: v3 presets ~50 % [HW], plus
~2-4 % for the control thread (SAADC scan, controller, LEDs, protocol), the config copies while
faders move (now word copies) and the runtime statistics; sync on adds ~4-6 % (31,250 bit-timer
interrupts/s). The new `threads%` diag line measures it.

Fixes in this round:
1. Duplicate Clean: the usbaudio images had "Clean" at index 0 plus `clean.json` in the
   factory table. v1-rc1 uses the factory table only. [HOST] (the old images are unchanged.)
2. Overload guard false trips (Ambient, reverb shed 14 times on hardware): windowed mean as
   above. Ambient was not changed: the reverb's cost is parameter-independent, so there is no
   cheaper Ambient setting; spike sources are reduced instead (no text on the port while the
   companion is connected; diag lines every 2 s instead of 4 lines per second), and the new
   diag line separates engine spikes from pre-emption. [HOST] / [UNTESTED]
3. Input clip: by design, no change. `in_clip` counts host samples at full scale before the
   input gain; the clipping (if any) happened on the Mac. Internally float with headroom and
   an output soft limiter. Remedy: lower the source, or the companion's input gain. [SRC]
4. T3/T4 blink on first fader touch: no cause found in the code (takeover cue, renderer, PWM
   update and PWM release checked). This image prints every soft-takeover state change (`K`
   lines) so the next occurrence can be pinned down. [SRC]
5. Engine `post()` copied the ~900 B config with the byte-wise libc memcpy (struct
   assignment) on every fader move; now word copies. [HOST]

Flash safety [SRC]: ADR-003 addresses re-verified against the board dts; slot0 shortened to
0x20000-0xFCFFF in the app overlay, settings partition 0xFD000-0xFEFFF, board `storage`
0xFF000 untouched; compile-time asserts + a runtime range check on every flash access +
`check_image.py --reserve`. The brief's "0xFF000 area" was not used: ADR-003 explicitly keeps
settings out of the board's `storage` page.

Not done / open: device-side user presets (owner decision: companion only); Windows; latency measurement.
(The guide PNG/PDF were re-rendered for 2026.11.25 and match the firmware.)


## What exists
| Area | State |
|---|---|
| DSP core (`firmware/dsp`) | 13 effects + None, 4-slot engine, admission control, tails, limiter, diagnostics. **[HOST]** |
| Controls (`firmware/controls`) | debounce, gesture state machine, soft takeover, controller, monochrome LED renderer. **[HOST]** |
| Sync out scheduler (`firmware/app/sync_out.c`) | 24 PPQN + PO pulses, drift-free. **[HOST]** |
| Simulator (`simulator/`) | WAV in/out through the real engine, `--list`, `--bench`. **[HOST]** |
| Integrated firmware (`firmware/app/zephyr_sp1fx`) | USB audio + engine, controls, volume, protocol, settings journal, sync jack, charge standby. Current release `v2026.11.25`. rc1 (watchdog resets), rc2, rc3 and rc5 ran on the owner's unit **[HW]**; 2026.11.25 works decently well with some minor bugs, not yet itemised **[HW, owner report 2026-11-25]**. Sync with external gear not separately confirmed. |
| Config sanitising (`engine_config_sanitize`) | repairs corrupt configs. **[HOST]** |
| USB audio in, I2S, codec drivers, ladder decode, LED PWM | adapted from Tape Looper (MIT). USB audio in from a Mac **[HW]** (usbaudio image A v1-v3, integrated rc2 on); iPhone host **[HW, owner report; date and image not recorded]**. Return to the host (image B, `zephyr_usbaudio_io`): **[UNTESTED]**. Windows: expected not to work (UAC2 patch not applied). |
| Persistence (`firmware/storage`) | versioned record + two-page power-loss-safe journal, write debounce, spare-page pre-erase. **[HOST]** On flash at 0xFD000-0xFEFFF: saves seen in the rc1-rc3 consoles **[HW]**; part of the owner's 2026-11-25 report **[HW, owner report]**. |
| Protocol (`docs/PROTOCOL.md`, `firmware/protocol`) | spec + C device side, byte-compatible with the companion's JS on golden frames, 100k-stream fuzz. **[HOST]** USB CDC transport with the companion **[HW, owner report 2026-11-25]**. |
| Companion (`companion/`) | Web Serial + demo device, Tape Looper-style UI, presets; grays out features the firmware does not declare. 62 Node tests + headless browser smoke test. Hosted on GitHub Pages (<https://amtypaldos.github.io/spfx/>). **Works with a real SP-1, some minor bugs not yet itemised [HW, owner report 2026-11-25]**; browser and OS not recorded. Connecting needs desktop Chrome/Edge; iOS cannot connect (no Web Serial in WebKit); Android untested. |
| Factory presets (`presets/`, `firmware/app/factory_presets.h`) | six presets, each runs through the real engine within budget. **[HOST]** |
| Build (`docs/BUILD.md`, `firmware/scripts`, `firmware/app/zephyr_min`) | Zephyr **v4.3.1** (Tape Looper's lock file pins this, not 4.1) + SDK 0.17.4 in `../toolchain`. Minimal heartbeat/watchdog/FN-power-off image builds: 17,316 B at 0x20000, bit-identical across 3 clean builds, `check_image.py` passes. **Verified on hardware (owner report, 2026-11-24, spare SP-1, flashed via Solderless): the image boots and track LED 1 blinks.** Not yet confirmed: steady blinking beyond the 5 s watchdog window, FN-hold power-off, behavior with USB plugged in. |
| Preset cycling (ADR-004) | FN + rocker, fade, flash + position bar, `PRESET_LOADED` event, C + companion. **[HOST]** Device-side user presets: **[TODO]** |
| Guide (`docs/guide/`) | printable quick-reference (schematic device drawing). |

## CPU: why effects were ~4x the declared cost (2026-11-24, v3)

Evidence key here: **[HW]** measured on the device by the owner, **[ELF]** read from the built
image (objdump/nm), **[SIM]** instruction-count emulation (`tools/fxprof_emu`, Unicorn +
Cortex-M4 cost table, zero-wait-state memory, no interrupts; not a measurement),
**[HOST]** host tests. Nothing below except the [HW] line was run on an SP-1.

- [HW] v2 image: Clean ~138 cycles/frame; every effect preset 2,270-2,430 (170-200 %) -> static.
- **Not the cause [ELF]:** the FPU is used: `-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard`,
  `CONFIG_FP_HARDABI=y`; no `__aeabi_f*`/`__addsf3`/`__mulsf3` in the image; `-O2`
  (`CONFIG_SPEED_OPTIMIZATIONS`) is applied to the DSP sources; the nRF52 I-cache is enabled
  (`CONFIG_NRF_ENABLE_ICACHE`, `soc.c`). libm in per-sample loops: only `floorf` (compressor every
  sample via `fx_exp2`, bitcrusher per held sample); `powf`/`expf`/`tanf`/`logf` were per block
  or per parameter change. Denormals: effects already flush their state; the M4 FPU has no
  denormal slow path as far as I know (source finding, unverified); a branch-free flush is now
  used in the reverb loop anyway.
- **Cause 1 [SIM]: the code really costs that much; the declared values were guesses ~3x low
  and left out the engine's own cost.** Model of the v2 code: Clean 132, Dub Station 1710 cycles/
  frame (reverb alone 580, delay 156, filter 111, saturation 98, engine glue 350). [HW]/[SIM]
  ratio for Dub Station ~1.36 (interrupts ~60-80/frame + flash wait states), consistent.
- **Cause 2 [ELF]: byte-wise `memcpy`/`memset`.** The toolchain's size-optimised picolibc
  `memcpy` is `ldrb/strb` one byte per loop (~5 cycles/byte). GCC turned the engine's per-slot
  dry-copy loops into `memcpy` calls: ~48 cycles/frame **per active slot** (190 of Dub Station's
  1710); every parameter change copied the ~900 B config twice byte-wise (+~190/frame while a
  fader moves); effect init/reset cleared up to 77 KB byte-wise (~6 ms in one 1.33 ms block);
  the USB ring copies were byte-wise too.
- **Cause 3 [SIM]: per-sample overhead from code shape:** state accessed through pointers
  (Zephyr builds with `-fno-strict-aliasing`, so every store reloads every field), per-sample
  `switch`, per-sample clamps/LFOs, per-sample one-pole smoothing that never settles in float.

What changed (v3), all [HOST]-tested, cost [SIM] (before -> after, cycles/frame):
| Change | Effect |
|---|---|
| Engine: no dry copy (the chain buffer IS the dry signal), in-place processing for 100 %-wet insert effects, smoothers snap to target (5e-4) so steady state runs constant-gain loops, gain targets (`powf`) recomputed only on change, NaN screen once per block, peaks as integer max, word copies (`fx_copy32`) for the mailbox | Clean 132 -> 97; per-slot glue ~60 -> ~25 |
| `fx_zero32`/`fx_copy32`, `fx_floori` (no `floorf`), `-fno-tree-loop-distribute-patterns` on the DSP, usbaudio `main.c` and `usb_audio_core.c` (no libc calls in the audio path: checked in the ELF) | |
| **Reverb at 12 kHz** (4:1 average-decimate, network, linear 1:4 upsample), block-rate LFOs, state in locals. **Intentional lo-fi** (owner decision): tail band-limited to ~5 kHz, some aliasing/imaging, 4-sample latency | 580 -> ~180 (incl. glue) |
| Delay: steady time = whole-sample delay (no interpolation), state in locals; glide path unchanged | 156 -> ~110 |
| Chorus/flanger/tape wobble: LFO every 16 samples, delay ramped linearly in between (< 0.02 sample deviation); tape drift low-pass at the 16-sample rate (variance-matched noise; its random sequence changed) | ~200/290 -> ~150/195 |
| Saturation and filter drive: **cubic soft clipper** `fx_softclip` (no divide) instead of the rational tanh: harder knee (within 0.1 of `fx_tanh`), **intentional sound change** | |
| Compressor: detector/gain computer once per 4 frames, gain ramped linearly | ~110 -> ~80 |
| Filter: per-sample `switch` -> mode coefficients; tremolo: one loop per waveform; bitcrusher: `fx_floori` | |
| **Overload guard** (`engine_overload_feed`, usbaudio v3): block work > 85 % of the period for 8 blocks -> fade out + switch off the most expensive live slot, then forced global bypass; `OVERLOAD` console line, `diag` fields; cleared by a preset change / new effect in the slot | [HOST] `tests/test_fxprof_core.c` |
| **Declared `cpu_cycles` now (UNMEASURED)**: [SIM] worst-case cost of the effect alone minus Clean, x1.3: Filter 130, Chorus 200, Delay 210, Reverb 240, Saturation 115, Flanger 200, Bitcrusher 125, Tremolo 115, Compressor 110, Tape wobble 255 (was 70/120/80/320/90/120/40/45/110/120). Budget stays 850. Companion table + golden frames updated. | presets: Dub 695, Boom Bap 590, House 780, Lo-Fi 625, Ambient 765 declared |

[SIM] presets now: Dub Station 673, Boom Bap 607, House 713, Lo-Fi Tape 607, Ambient 771 cycles/
frame (were 1710/1615/1800/1256/1849). Expected on the device x1.3-1.4 plus interrupts:
**~900-1100 = 68-83 %, untested**; House and Ambient are closest to the guard's 85 %.
Output vs the v2 code on the fxprof signal [HOST, scratch comparison, 2 s per case]: Clean,
filter (no drive), delay, bitcrusher, tremolo differ by < 3e-4 (difference 68-80 dB below the
signal: the smoother snap); filter drive, saturation, compressor, chorus/flanger, tape wobble,
reverb differ by design (waveform SNR 2-29 dB; for modulated delays that is mostly a sub-sample
time shift, not noise). Not listened to. Tests: no existing accuracy test was loosened; only the
admission-arithmetic tests (C and companion JS) were updated for the new declared values.
Reverb memory declaration kept at 43,116 B (uses 10,868) to keep memory admission and the
protocol unchanged.

Images (built, check_image PASS, reproducible, **not run on hardware** when this was written): `sp1fx-fxprof.bin`
(SHA-256 81c9b1de...0443; profiling, silent, docs/BRINGUP_FXPROF.md) and
`sp1fx-usbaudio-in-v3.bin` (315d7eef...e00f; docs/BRINGUP_USBAUDIO.md "v3").
Later: v3 ran on the owner's unit at about 50 % CPU per preset [HW, see the Hardware log]; fxprof has no recorded
result, so the declared values are still unmeasured.
Next: owner runs fxprof -> replace the declared values with measured ones.

## Test results (`make test`: 12 C test binaries; `node --test companion/tests/*.test.mjs`: 62; all pass, 0 warnings; rerun 2026-11-25)

The per-suite check counts below were recorded at v1-rc1 and earlier; the suites have grown since.
- v1-rc1 additions: `test_app_logic` 75,359 checks (save/erase scheduling incl. a 2 h simulated session with the real journal, console mode switch, 0x00 separator through the C parser, quiet detector, rate limiter); `test_controls` +volume grid/dB/LED bar, one Clean, volume kept on preset load (318 total); `test_storage` +spare pre-erase and power cut during it (2,725); `test_fxprof_core` windowed guard (271,539); `test_protocol` VOL+ event golden frame regenerated from the JS for the 2 dB grid (903).
- Also: `test_storage` 1,426 checks, `test_protocol` 903, `test_presets` 557, `test_controls` 172.
- `test_dsp`: 2,382 checks. Parameter map/unmap, silence, 16 parameter corners x every effect with loud noise, automation stability, stereo isolation, filter frequency response (LP/HP), delay timing exact to the sample, feedback ratio, reverb decay, chorus delay, tremolo depth, compressor level, fast-math accuracy, recovery after NaN.
- `test_fxprof_core`: 250,922 checks. Every profiling case admitted, finite, bounded, not silent; signal deterministic and looping; overload guard (spikes ignored, sheds most expensive slot first, fade without click, forced bypass, clear, init blocks ignored, disabled); `fx_floori` exact vs floorf, `fx_exp2`, `fx_softclip` (odd, monotonic, bounded, within 0.1 of fx_tanh), `fx_flush_fast` (exact above 2e-11, never denormal), word copy/clear, `fx_dl_q` identical to the old rounding.
- `test_engine`: 36,926 checks. Wet/dry, bypass, global bypass, assignment preserves wet/bypass and per-effect params, memory + CPU admission with rollback, 2,000 random reassignments never overlap memory, multiple instances, NaN/Inf input, hot-signal limiter, no pops when switching effects, tails survive bypass, config repair, chain order.
- `test_controls`: 119 checks. Debounce, tap vs hold, rocker only on held channel (and only if pressed after it), wrap-around, repeat, chord, PLAY, volume steps/repeat, edit mode, soft takeover (approach, cross-over, jitter, NaN, resync), FN-hold power-off, admission error LED, LED encodings, sync scheduling over a simulated 10 min.

### Bugs the tests found (fixed)
1. `fx_log2` was off by +1 -> compressor read every level 6 dB hot.
2. Delay time glide stalled up to ~4 samples short of target (float precision) -> fixed with a minimum glide step.
3. Filter "zero resonance" was Q=0.5 (-6 dB at cutoff); now Butterworth.

## Known issues / limitations
- Replacing an effect drops the old effect's tail abruptly (new effect fades in, old one is cut). Acceptable for now; revisit with cross-fade.
- Saturation and bitcrusher are not oversampled; aliasing at high settings is expected.
- Delay max 400 ms (RAM); reverb ~43 KB; delay ~77 KB. With a 150 KB pool, "delay + two reverbs" is rejected by design.
- CPU numbers in effect descriptors are **UNMEASURED estimates** (instruction-count emulation x1.3, see "CPU" above). Host speed is not a proxy. Real numbers: run `sp1fx-fxprof.bin` (docs/BRINGUP_FXPROF.md).
- 8 LEDs, each a single dimmable LED (4 track + 4 beside PLAY). "Length" encodings are impossible; patterns use brightness/blink only. PWM gamma and visibility floor need tuning on a device.
- Rocker is two momentary buttons. The ladder decode thresholds come from Tape Looper and decoded every button correctly on the owner's unit [HW, controls image and integrated rc3].
- Soft-takeover pickup window (2.5%) and deadband (0.4%) are guesses pending real fader noise measurements.
- Default config (no saved settings) starts with all slots bypassed and master at 75 % (-15 dB, -21 dBFS ceiling with the -6 dB trim).

## Next steps (suggested order)
The original plan (persistence, protocol, presets, build environment, first flash) is done.
1. Itemise the minor bugs from the owner's 2026-11-25 report and fix them one at a time, one staged image each.
2. Sync jack with real gear (EP-133 / EP-40 / PO / Volca): not separately confirmed (BRINGUP_SP1FX.md "Stage 4").
3. Run `sp1fx-fxprof.bin` and replace the declared effect `cpu_cycles` with measured ones.
4. Battery %: report `batt_raw=` values (with and without USB, and nearly empty) so the divider constant can be calibrated.
5. Measure the jack levels and the USB->headphone latency (calculated or unknown so far).
6. Open decisions: image B (USB return to host, untested), Windows (UAC2 patch not applied), the USB threads' ~21 % CPU.
Every flash still needs the owner's explicit approval (AGENTS.md).

## Known discrepancies / open items (from review)
- Reverb memory: firmware declares 43,116 B, the companion's table says 43,120 (aligned). Cosmetic; the device is authoritative for admission.
- Companion admission prediction sums memBytes only; the engine also counts state bytes and fragmentation.
- Sync jack: BPM and an on/off switch (companion only, **saved and restored at power-up**, not part of presets) are stored and scheduled. The timer-driven MIDI/PO driver (`sync_hw.c`) is in the sync image (serial log [HW], no gear) and in the integrated firmware; sync with external gear is not separately confirmed (the owner reports everything tested). Still missing: any tempo-synced effect.
- METERS resets held peaks, which also affects the output-level LEDs while a host is subscribed.
- Event ring drops the oldest events silently if the host stops polling.
- Bug found in review: companion step-parameter mapping (round vs floor) disagreed with firmware; fixed and tested.
- Minimal image: when USB is plugged in, FN-hold enters SYSTEM_OFF and the device may stay dark until FN is pressed or USB is replugged (Tape Looper soft-resets instead). Pins, PWM ownership of the LED pin, and watchdog-channel assumptions are unverified guesses from Tape Looper's source.

## Hardware log (owner-reported; no automated evidence)
- 2026-11-25 (owner report by chat, later the same day): "Everything has been tested and it's a little buggy but works decently well." Recorded as: integrated firmware (latest image, `sp1fx-2026.11.25.bin`; the owner did not name it) and companion work decently well, with some minor bugs, not yet itemised. No console log recorded. Sync with external gear not separately confirmed; the calculated levels and the battery % stay uncalibrated; image B and Windows are not covered.
- Owner report, date and image not recorded (listed in AGENTS.md "Decisions already made"): an iPhone works as a USB audio host, as does the Mac (Mac: see 2026-11-24 below).
- 2026-11-25 (owner report by chat): "This has been tested and works on a real SP1": the companion web app works with a real SP-1 over USB (Web Serial). Not recorded: firmware image (rc6 or 2026.11.25), browser/OS, which controls were exercised.
- 2026-11-24 (owner-run): `sp1fx-v1-rc5.bin`: everything works incl. the charge standby display -> rc6 adds the fuel gauge.
- 2026-11-24 (owner-run, console read live by the lead): `sp1fx-v1-rc3.bin`: controls fixed (scanner works), power on/off and presets fine, no resets; control-loop starvation near-misses at ~99 % CPU -> rc4.
- 2026-11-24 (owner-run, console read live by the lead): `sp1fx-v1-rc2.bin` runs steadily (stalls=0, no crash); FN-hold power off (1.5 s) fired by accident while cycling presets; controls dead in some boots after a SAADC scan timeout; overload guard shed and stayed latched -> rc3.
- 2026-11-24 (owner-run, console read by the lead): `sp1fx-v1-rc1.bin` resets by watchdog every ~6-20 s (see "v1-rc2" above). Superseded by rc2 (rc2 ran later, see above).
- 2026-11-24: `sp1fx-min-heartbeat.bin` (SHA-256 18afab48...592667) flashed with Solderless to the spare unit; LED 1 blinks. This confirms: bootloader accepts an app linked at 0x20000, our reset/vector layout is valid, LED pin P0.29 is right.
- 2026-11-24: `sp1fx-tone.bin` (SHA-256 87886d14...433f9): owner reports left channel low tone, right channel high tone, "sounds great". This confirms (owner-observed) the CS42L42/TAS2505 init, I2S slave clocking from the 3.072 MHz oscillator, and channel order. Not yet reported: which output was heard (speaker vs headphones), LEDs 2-4, serial status line, speaker mute on headphone insert, pop-free switching.
- Finding from the tone build: `nfct-pins-as-gpios` in the board dts has no effect in Zephyr 4.3.1 (it is only read from `&uicr`). Making it effective would write UICR.NFCPINS (outside our image) and reset the chip: do not change without an explicit decision. P0.09 (TAS2505 reset) works as a GPIO because this unit's UICR already allows it.
- 2026-11-24: `sp1fx-sync.bin` (SHA-256 12255e2c...3073d) flashed by the owner; serial log pasted (observed): modes cycle with FN taps, MIDI clock count rises 48/s at 120 BPM, PO pulses scheduled 4/s, 0 dropped bytes, HFXO on. Anomalies (from reading sync_hw.c, cause not proven): bit-timer ISR rate about 31,050/s vs 31,250 nominal (about 0.6% merged interrupts) and the `late` counter rising about 550/s; the reported max latency of 31 us is the measurement ceiling (timer clears at 32 us), so the true worst case is hidden. Possible fix if gear shows errors: hardware-generated edges (SPIM/PWM DMA) instead of ISR-written bits. **Real-gear test (EP-133 / EP-40 / PO / Volca) pending: owner will test later.**
- Pending owner tests: `sp1fx-controls.bin` (checklist in docs/BRINGUP_CONTROLS.md), sync with real gear. Pending build: USB audio images (agent running). [Later: the controls image ran on 2026-11-24 (below); sync with external gear is still not separately confirmed.]
- 2026-11-24: USB audio images built (not yet flashed): `sp1fx-usbaudio-in.bin` (A) and `sp1fx-usbaudio-io.bin` (B). **Architecture finding:** the nRF52840 USB controller has exactly ONE isochronous IN and ONE isochronous OUT endpoint. Image A uses the IN endpoint for explicit feedback, so image B (return stream to the host) must use implicit feedback instead (no feedback endpoint): expected to work on macOS/Linux, **not on Windows' built-in driver**. Tape Looper's UAC2 patch (Windows feedback fix) is NOT applied because build_firmware.sh refuses a modified Zephyr checkout; Windows is expected to fail on image A (Code 10). Needs an owner decision. Engine pool 150 KiB; RAM 185-189 KB of 262 KB used.
- Pending owner tests: USB audio A then B (docs/BRINGUP_USBAUDIO.md). First real CPU-per-preset numbers will come from the A console. [Later: A v1-v3 ran (below); B has no reported result.]
- 2026-11-24 (owner-run, console log captured by me): `sp1fx-controls.bin` OBSERVED working on the spare SP-1. All 10 buttons decode correctly (raw ladder values: T1-T4 L1 = 214/405/732/1216, PLAY 908; VOL+/VOL- L2 = 1810/729; FWD/REV L2 = 1209/405). Faders 1-4 span raw 0..~3680 (0..100%), smooth, no reversals. Soft-takeover cue and edit mode (FN+T2) work (owner-observed LED behaviour). Effect cycle direction correct (FWD = next, REV = previous, wraps through None); admission refusal (`REJECTED Delay status=2`, old effect kept); FN+rocker presets step and wrap (Boom Bap, Dub Station, Clean, Ambient, Lo-Fi Tape, House); bypass tap; volume 75% <-> 81%; PLAY global bypass (walking LED); FN-hold 1.5 s power-off. Main-loop time peaked at 3.2 ms (limit 8 ms) at preset loads. Corrections to the docs: slots boot ENABLED with wet 0% (byp=0000), not bypassed. Still unobserved: the checklist items for LED brightness steps and the "blink on T3/T4 on first fader touch" the owner mentioned (console reported no pickup-needed state at boot, so that blink was not the takeover cue; cause unknown, possibly leftover bootloader PWM on the LED pins).
- 2026-11-24 (owner-run, console-captured): `sp1fx-usbaudio-in.bin` (v1) OBSERVED: USB audio from a Mac plays through the real engine on the SP-1 (speaker), 48 kHz, drift feedback converged (~48.000 frames/ms), 60+ s with 0 underruns/overruns/I2S errors; first real CPU numbers: Clean preset (all bypassed) about 130-215 cycles/frame average, peaks 400-490; the Mac cannot control the volume (no UAC2 volume control); output peak only -15 dBFS because master 75% and the analog stages were set quiet on purpose. **CRASH OBSERVED:** the first FN tap (Clean -> Dub Station) hung the firmware: static, then silence, watchdog reset (`rr=2`) after about 5 s, device recovered by itself and the Mac stream resumed.
- Crash analysis (subagent, not reproduced on hardware): two real engine bugs found and fixed (non-atomic `engine_apply_config` race with the audio thread; unchanged slots kept running at a stale layout after a config change), neither proven to be THE cause. Leading unproven hypothesis: Dub Station costs more CPU than the budget on the real M4F, so the priority-0 audio thread starves the main thread and the watchdog feed. Mitigations in v2: staged-config mailbox, init budget per block, starvation guard, audio stack 6 KB, crash dump (`CRASH:` line on next boot) and diagnostics (`diag` line). v2 images: `sp1fx-usbaudio-in-v2.bin` (SHA-256 9da4341d...5cd3), `sp1fx-usbaudio-io-v2.bin` (fb8b3efa...2ab7). NOT yet flashed. Retest steps: docs/BRINGUP_USBAUDIO.md.
- Declared effect CPU costs in the effect descriptors are estimates written before any measurement; the Clean passthrough already costs more than expected, so treat all declared numbers as unreliable until measured per preset on the device.
- 2026-11-24 (owner-run, relayed by the lead; console not seen by me): `sp1fx-usbaudio-in-v3.bin`: the six presets run at about 50 % CPU, no crashes. Ambient: average ~49 %, occasional blocks ~1,190 cycles/frame (89 %), the overload guard shed the reverb slot 14 times. `in_clip` counted (hot Mac source). Master 0.75 is quiet and the Mac cannot change the volume. These led to the v1-rc1 changes above.
- 2026-11-24 (owner-run, console): `sp1fx-usbaudio-in-v2.bin` OBSERVED: no crash on preset changes, but Clean ~138 cycles/frame and every effect preset 2,270-2,430 cycles/frame (170-200 % CPU), audio static. Analysis and fix (not yet run on hardware): see "CPU" section; new images `sp1fx-fxprof.bin`, `sp1fx-usbaudio-in-v3.bin`.

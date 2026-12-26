# Silt

Silt is an OP-XY send effect with a mono texture stage and stereo return for sample-rate reduction, signal-dependent digital noise and a compact atmospheric tail. Its display fills the area below the SDK's two-row parameter header with an animated chase. New instances start with Alias 50, Mix 70, Spread 40 and Reverb 40 on the preview scales. Clock starts at 40, Tone at 50, Noise at 0 and Rate at 100.

## Controls

Press an encoder to switch between pages. The OP-XY header uses the SDK two-digit scale (00 through 99). The tester sliders use 0 through 100, or 0 through 200 for Mix. Mix reaches the full processed signal at the midpoint and isolates the effect at maximum. The piano preview labels these positions 100 and 200.

| Page | Control | Sound |
| --- | --- | --- |
| 1 | Alias | Level of the filtered digital residue |
| 1 | Clock | Residue sample clock, 2–14 kHz, with slight drift between the endpoints |
| 1 | Tone | Crossfades from an octave-down alias layer to the brighter original |
| 1 | Mix | 0 is dry, 100 is the full processed signal, 200 removes the original and lifts the effect layer by up to 20% |
| 2 | Noise | Adds dark grain up to 50 and brighter quantization noise above 50 |
| 2 | Rate | Sample-and-hold clock, 1–44.1 kHz, increasing clockwise |
| 2 | Spread | Level of two slowly moving stereo taps |
| 2 | Reverb | Reverb level and feedback, increasing together |

For an initial Rain World-inspired setting, try Mix 70, Alias 50, Clock 60, Tone 50, Noise 30, Rate 100, Spread 35 and Reverb 45. Clock 60 is approximately 9.2 kHz. This is a starting point for listening, not a reconstruction of a specific track.

Alias uses its own sample-and-hold clock, with slow drift of up to 0.25%. A tracking filter and a second high-pass near 1.5 kHz reduce the original note in this layer. At low Tone a two-head granular delay shifts the residue down roughly an octave, with a short latency and grain texture. The added Alias and Rate signals roll off gently above 9 kHz. The dry path stays unfiltered.

Noise adds randomized quantization error scaled and limited by the input envelope. Each pair of frames shares an envelope update based on both input magnitudes. The grain filter runs at 22.05 kHz using the first input in each pair before Rate. The silence gate checks each frame. Zero adds no noise and the added texture stops with the input. Below 50, Noise emphasizes a dark filtered texture. Above 50 the first sample in each pair gradually takes on a randomized polarity to restore the bright edge.

The wet path averages left and right before Rate, Noise and Alias. A hard-panned source reaches this stage 6 dB lower than an identical signal on both channels. Opposite-polarity channels cancel. Spread creates width from this mono texture with two independently delayed, interpolated taps. With Spread and Reverb off, the fully wet output is centered. Spread and the diffuse part of Reverb share a high-pass filter near 300 Hz. Both run at 11.025 kHz on four-frame averages. Two input allpasses feed four damped feedback delays. One delay moves slowly, updating its position every 512 input frames (11.6 ms). The effect interpolates the stereo return back to 44.1 kHz. Two opposite-polarity early reflections at 43.5 and 46.4 ms use the difference between adjacent full-rate samples to preserve brightness. The processed path uses 16-bit samples and heavy settings can saturate.

Silt mixes dry and wet inside the callback and declares `dryLevel` zero. At a full send, Mix blends the original stereo input into the processed return up to the midpoint. Beyond the midpoint the effect subtracts the same mono input from both return channels, preventing the original stereo difference from leaking into the isolated effect. Rate reduction can therefore produce phase cancellation and an effect-only signal may be quiet when every effect is off. At partial send, and with multiple tracks or sends, the stock mixer also affects the result.

## Audition and test

Silt targets Open-XY SDK 2 and uses a schema 2 definition. CI pins [the tested SDK revision](https://github.com/etcetc000/open-xy/commit/a77247ab0a5bfff934ecf32e180072799e126f76). The migration preserves all eight saved slots and mappings from Silt `e03a6d2`.

Run these commands from Silt with the SDK checkout at `../open-xy-silt-sdk2`. Substitute your SDK 2 path if it differs.

```sh
python ../open-xy-silt-sdk2/sdk.py test --machine .
python ../open-xy-silt-sdk2/sdk.py test --machine . --firmware
```

The first command runs the C++17 host tests and builds the browser effect. The second also checks the native module with the pinned Blackfin tools. The SDK builds the parameter header automatically. For editor completion, run `python ../open-xy-silt-sdk2/sdk.py definition generate --machine .` and add `.opxy/generated` to your include paths.

For the SDK workbench, build an effect with `python ../open-xy-silt-sdk2/sdk.py preview --machine . --out ../open-xy-silt-sdk2/local/silt-preview-001` using a fresh output directory. Load it beside a synth as described in the [preview guide](https://github.com/etcetc000/open-xy/blob/staging/docs/preview.md#send-effects).

## Display and piano tester

Canopy reserves the top 38 pixels for both rows of OP-XY settings. The six rooms occupy the remaining 480 × 182 pixels. A single uniform scale keeps the vents, animals and fan in proportion across the wider layout. A white field mouse escapes a crested lizard across three levels of a flooded factory. Each animal jumps gaps, climbs poles and disappears into a vent. Three lights follow the duct bend. After the lizard's last pulse, the vents stay dark for one second of active playback before the next chase starts on one of the seven other routes. Its random sequence is independent of the sound.

All six backgrounds share Chainwell's platforms, vents and chase routes. While the page is visible, each room holds for seven seconds, then fades into the next over one second. The rooms cycle through Chainwell, Drydock, Outfall, Viaduct, Thicket and Dynamo, then return to Chainwell. The display changes the opacity of individual scenery shapes behind the platforms. In Outfall, two streams fall from the grates and break into spray and foam. Dynamo's fan turns once every 16 seconds. The cycle, water and fan continue during silence.

One input activity word drives the chase and the weather. Eight stereo frames per block are sampled in rotation, with a 116 ms hold. Alias sets the rain density from a clear sky at zero to 32 streaks at maximum. Noise changes rain speed. Clock and Rate set the chase pace, Spread opens the gap and Reverb raises the mouse's jump. Quiet input pauses the chase and weather. Reduced motion holds the opening room and pose.

From this machine folder, run `python ../open-xy/local/silt-audition/launch.py --open` on the development machine. Pick a starting room while the piano or a local file plays. The 1:1 button shows the complete 480 × 220 display at native size where space permits. Drag one of the four header columns or move its slider to edit the active value. Click the header or use the page buttons to switch pages.

Run `python ../silt/tools/pedals.py ../silt` from the SDK folder to regenerate the artwork, layout and node count. An optional final argument from 0 to 5 selects the starting room. Each build includes all six rooms in a single SVG. Keep `panel.svg.fragment`, `layout.h` and `definition.json` together. The device and tester use the same C++ display callback. Hardware timing, font rasterization and the device mixer still need a device check.

[The previous Canopy pedal artwork](artwork/canopy-pedal.svg.fragment) is archived separately. It uses the original pedal layout and node assignments. Only the full-width panel is used by this build.

## Older experimental projects

Earlier versions processed stereo channels independently. Saved settings still load, but the wet signal now starts in mono. For wide sources, use a lower Mix to keep more of the original stereo image.

The Mix range changed during development. Existing experimental projects retain the same saved position, so their mix sound will change.

The earlier Bits control occupied the same saved parameter slot. Existing experimental projects retain its saved value as Noise, so reset Noise to zero when loading them.

## Hardware

Run [QA.md](QA.md) on an authorized device build. Host checks and browser playback do not establish device performance or acceptance. Before a catalog submission, follow the SDK hardware profiling guide and include the revision-bound CPU record, including both average and peak. Hardware timing for quarter-rate spatial processing and half-rate Noise is pending.

The source is covered by [LICENSE](LICENSE).

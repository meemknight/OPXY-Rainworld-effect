# RainWorld

RainWorld is a free, unofficial send effect for the OP-XY. It aims to capture the lo-fi sound of the *Rain World* and *Rain World: Downpour* soundtracks.

I’m not affiliated with Videocult, Akupara Games, or the creators of the game or its soundtracks. This project has no official endorsement.

RainWorld combines clock-driven aliasing, signal-dependent noise and saturation with a spacious stereo reverb. An animated chase fills the display below the two rows of controls.

New instances start with Alias 50, Mix 70, Spread 40 and Reverb 40 on the preview scales. Clock starts at 40 and Tone at 50. Noise and Saturation both start at 0.

## Controls

Press an encoder to switch between pages. The OP-XY header uses the SDK two-digit scale (00 through 99) for continuous controls. The tester sliders use 0 through 100, or 0 through 200 for Mix and Noise. Mix reaches the full processed signal at the midpoint and isolates the effect at maximum. The piano preview labels these positions 100 and 200.

| Page | Control | Sound |
| --- | --- | --- |
| 1 | Alias | Level of the filtered digital residue |
| 1 | Clock | Residue sample clock, 2–14 kHz, before modulation |
| 1 | Tone | Blends from the octave-down alias texture at 0 to the direct alias texture at 100 |
| 1 | Mix | 0 is dry, 100 is the full processed signal, 200 removes the original and lifts the effect layer by up to 20% |
| 2 | Noise | Dark grain to 50, brightening to 100. From 100 to 200 the same bright grain fades to silence |
| 2 | Saturation | Rounds peaks and adds harmonics before Spread and Reverb. Zero bypasses saturation |
| 2 | Spread | Level of two moving stereo taps. Above 75 the reverb sounds a little farther away |
| 2 | Reverb | Reverb level and feedback, increasing together |

For an initial Rain World-inspired setting, try Mix 70, Alias 50, Clock 60, Tone 50, Noise 30, Saturation 35, Spread 35 and Reverb 45. Clock 60 is approximately 9.2 kHz.

To hear Saturation by itself, set Mix to 100 and turn Alias, Noise, Spread and Reverb down to zero. Play a chord with a sharp attack, then raise Saturation from 0 to 50 and 100. Listen for rounder peaks, a fuller sustain and more grit where the notes overlap. The result depends on the send level. At high settings loud sources can get quieter.

Saturation blends a soft-clipped signal into the mono path after Alias and Noise. It averages pairs at 22.05 kHz, applies more drive and level compensation as Saturation rises, and interpolates back to 44.1 kHz. The parallel clean component stays at full rate. This keeps the upper harmonics softer. At zero, the entire stage is skipped.

Two overlapping heads play the alias residue at half speed to make the lower octave. The alias clock keeps its original subtle movement of up to 0.25%.

Alias retains the original note underneath its added texture. A tracking filter and a second high-pass near 1.5 kHz reduce the original note in this layer. The added Alias signal rolls off gently above 9 kHz. The dry path stays unfiltered.

Noise adds randomized quantization error scaled and limited by the input envelope. Each pair of frames shares an envelope update based on both input magnitudes. The grain filter runs at 22.05 kHz using the first input in each pair. The silence gate checks each frame. Zero adds no noise and the added texture stops with the input. Below 50, Noise emphasizes a dark filtered texture. From 50 to 100 the first sample in each pair gradually takes on a randomized polarity to restore the bright edge. Above 100 the texture stays at its brightest and only the limited grain is attenuated. Noise 150 gives half the grain amplitude, and Noise 200 leaves the source alone. On the OP-XY, 100 in the tester is halfway through the knob travel.

The wet path averages left and right before Noise and Alias. A hard-panned source reaches this stage 6 dB lower than an identical signal on both channels. Opposite-polarity channels cancel. Spread creates width from this mono texture with two independently delayed, interpolated taps. With Spread and Reverb off, the fully wet output is centered. Spread and the diffuse part of Reverb share a high-pass filter near 300 Hz. Both run at 5.5125 kHz on eight-frame averages. This saves CPU and makes bright material sound darker when you isolate the stereo return. The dry path and Alias still run at 44.1 kHz. Two input allpasses feed four damped feedback delays. One delay moves slowly, updating its position every 512 input frames (11.6 ms). The effect interpolates the stereo return back to 44.1 kHz. Two opposite-polarity early reflections at 43.5 and 46.4 ms use the difference between adjacent full-rate samples to preserve brightness. From Spread 75 to 100, the bright reflections drop by up to 25% and the signal feeding the diffuse tail rises by up to 12.5%. The decay time stays the same. With Reverb off, Spread only controls the two moving taps. The delay lines and temporary audio buffers use 24,064 bytes per instance.

On the OP-XY, the SDK raises the send by eight bits before processing and lowers the output by the same amount (`busShift` 8). This gives quiet sends more resolution in the 16-bit effects. A raw send reaching 1/256 of Q31 full scale can clip on the way in, even with Mix at zero. If several loud tracks overload the send, lower their send levels. The browser and the isolated CPU benchmark feed the effect directly.

The mixer keeps the original center signal in 32-bit precision. Only the changes made by the effects use 16-bit samples. With the layers off, a centered input passes unchanged up to the Mix midpoint. Stereo input narrows toward mono as Mix rises. The second half of Mix fades the center out completely.

With Alias active, the effect checks 16 samples of the mono signal per block, rotating through all four offsets. Peaks above about −3.7 dBFS inside the effect turn down the added alias layer on the next block and reduce the spatial return more gently. The gain recovers over a few hundred milliseconds. Dry gain stays unchanged. Very loud or brief peaks can still saturate the 16-bit wet path.

RainWorld mixes dry and wet inside the callback and declares `dryLevel` zero. At a full send, Mix blends the original stereo input into the processed return up to the midpoint. Beyond the midpoint the effect subtracts the same mono input from both return channels, preventing the original stereo difference from leaking into the isolated effect. The isolated return can be quiet when every effect is off. At partial send, and with multiple tracks or sends, the stock mixer also affects the result.

## Audition and test

RainWorld targets Open-XY SDK 2 and uses a schema 2 definition. CI pins [the tested SDK revision](https://github.com/etcetc000/open-xy/commit/a77247ab0a5bfff934ecf32e180072799e126f76).

Run these commands from the machine folder with the SDK checkout at `../open-xy-silt-sdk2`. Substitute your SDK 2 path if it differs.

```sh
python ../open-xy-silt-sdk2/sdk.py test --machine .
python ../open-xy-silt-sdk2/sdk.py test --machine . --firmware
```

The first command runs the C++17 host tests and builds the browser effect. The second also checks the native module with the pinned Blackfin tools. The SDK builds the parameter header automatically. For editor completion, run `python ../open-xy-silt-sdk2/sdk.py definition generate --machine .` and add `.opxy/generated` to your include paths.

For the SDK workbench, build an effect with `python ../open-xy-silt-sdk2/sdk.py preview --machine . --out ../open-xy-silt-sdk2/local/rainworld-preview-001` using a fresh output directory. Load it beside a synth as described in the [preview guide](https://github.com/etcetc000/open-xy/blob/staging/docs/preview.md#send-effects).

## Display and piano tester

Canopy reserves the top 38 pixels for both rows of OP-XY settings. The six rooms occupy the remaining 480 × 182 pixels. A single uniform scale keeps the vents, animals and fan in proportion across the wider layout. A white field mouse escapes a crested lizard across three levels of a flooded factory. Each animal jumps gaps, climbs poles and disappears into a vent. Three lights follow the duct bend. After the lizard's last pulse, the vents stay dark for one second of active playback before the next chase starts on one of the seven other routes. Its random sequence is independent of the sound.

All six backgrounds share Chainwell's platforms, vents and chase routes. While the page is visible, each room holds for seven seconds, then fades into the next over one second. The rooms cycle through Chainwell, Drydock, Outfall, Viaduct, Thicket and Dynamo, then return to Chainwell. The display changes the opacity of individual scenery shapes behind the platforms. In Outfall, two streams fall from the grates and break into spray and foam. Dynamo's fan turns once every 16 seconds. The cycle, water and fan continue during silence.

One input activity word drives the chase and the weather. Eight stereo frames per block are sampled in rotation, with a 116 ms hold. Alias sets the rain density from a clear sky at zero to 32 streaks at maximum. Noise changes rain speed up to 100. Clock sets the chase pace, Spread opens the gap and Reverb raises the mouse's jump. Quiet input pauses the chase and weather. Reduced motion holds the opening room and pose.

From this machine folder, run `python ../open-xy/local/silt-audition/launch.py --open` on the development machine. Pick a starting room while the piano or a local file plays. The 1:1 button shows the complete 480 × 220 display at native size where space permits. Drag one of the four header columns or move its slider to edit the active value. Click the header or use the page buttons to switch pages.

Run `python ../silt/tools/pedals.py ../silt` from the SDK folder to regenerate the artwork, layout and node count. An optional final argument from 0 to 5 selects the starting room. Each build includes all six rooms in a single SVG. Keep `panel.svg.fragment`, `layout.h` and `definition.json` together. The device and tester use the same C++ display callback. Hardware timing, font rasterization and the device mixer still need a device check.

[The previous Canopy pedal artwork](artwork/canopy-pedal.svg.fragment) is archived separately. It uses the original pedal layout and node assignments. Only the full-width panel is used by this build.

## Older experimental projects

The OP-XY lists this effect as `rainworld`. Earlier builds used `silt`. Projects store numeric effect and page assignments, and all eight control slots are unchanged. For upgrades from Silt, use the layout from the first renamed build to retain those assignments. Presets and project companions that refer to `silt` by name may need to be recreated.

Saturation takes the second encoder of page two. The SDK uses the short label `Saturate` and keeps the original `tape` ID for saved settings. Saved projects retain the knob position, so an old Speed of `1/2` or Rate of 100 loads with Saturation at 100. Turn Saturation down to 0 for the previous sound. Projects from before the Noise range doubled also need the old Noise position halved.

Earlier versions processed stereo channels independently. Saved settings still load, but the wet signal now starts in mono. For wide sources, use a lower Mix to keep more of the original stereo image.

The Mix range changed during development. Existing experimental projects retain the same saved position, so their mix sound will change.

The earlier Bits control occupied the same saved parameter slot. Existing experimental projects retain its saved value as Noise, so reset Noise to zero when loading them.

## Hardware

### OP-XY CPU measurements

Three consecutive runs of the Open-XY SDK 2 effect benchmark (`opxy-effect-callback-v2`) on OS 1.2.1 measured [`b466495`](https://github.com/meemknight/OPXY-Rainworld-effect/commit/b4664957697390fd157dac8132e036cf197116c4). Each run processed 1,500 stereo blocks of 64 frames at the default settings.

| Run | Mean block cost | Highest block cost |
| --- | ---: | ---: |
| 1 | 2.821% | 3.177% |
| 2 | 2.823% | 3.192% |
| 3 | 2.821% | 3.200% |
| **Median mean and highest peak** | **2.821393%** | **3.199817%** |

Both figures are within Open-XY’s 3.5% recommendation. The SDK accepted all three captures with the expected report count. These figures cover the effect callback alone. They exclude the SDK send-level shifts, stock mixing, graphics and other tracks. Heavy settings and live projects can cost more.

Firmware SHA-256 `a726548a41e3be607375407b463ffef188d39270243a949382a3be70cde33a90`

See [QA.md](QA.md) for the full device checklist, including quiet sends and busy projects, and [Open-XY’s profiling guide](https://github.com/etcetc000/open-xy/blob/staging/docs/profiling.md) for the measurement procedure.

The source is covered by [LICENSE](LICENSE).

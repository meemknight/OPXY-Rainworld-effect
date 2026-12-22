# Silt

Silt is a stereo OP-XY send effect for sample-rate reduction, signal-dependent digital noise and a compact atmospheric tail. It uses the stock effect page. Its default Mix is zero, so a newly loaded effect passes the input cleanly at a full send.

## Controls

Press an encoder to switch between pages. The stock device page displays normalized values from 0 to 100. Mix reaches its full processed setting at 50 on the device and its effect-only setting at 100. The browser shows Mix from 0 to 200.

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

Noise adds randomized quantization error scaled and limited by the input envelope. Zero adds no noise and the added texture stops with the input. Below 50, Noise emphasizes a dark filtered texture. Above 50 its brighter edge gradually returns.

Spread uses interpolated moving stereo taps. Spread and Reverb share a low cut near 300 Hz. Two input allpasses feed a four-line reverb with a slowly moving delay. The first reflections come through before damping, so the following echoes get darker. The processed path uses 16-bit internal samples. The output is level-limited, and heavy settings can saturate.

Silt mixes dry and wet inside the callback and declares `dryLevel` zero. At a full send, Mix controls the complete blend. Beyond the midpoint the effect-only signal is calculated by subtracting the original input from the processed result. Rate reduction can therefore produce phase cancellation and an effect-only signal may be quiet when every effect is off. At partial send, and with multiple tracks or sends, the stock mixer also affects the result.

## Audition and test

With the SDK beside this folder, run `python ../open-xy/local/silt-audition/launch.py --open`. The local workbench compiles the actual DSP to WebAssembly, includes a synthesized piano phrase, accepts a local audio file and exposes all eight controls. It does not emulate the device mixer or CPU. Restart the launcher after changing the source. If the browser cannot run at 44.1 kHz, clock and delay timing differ.

Run `python ../open-xy/sdk.py test --machine .` with a host C++ compiler. The native module can be checked with `python ../open-xy/sdk.py compile --machine . --out ../silt-builds/compile-NNN` using a fresh output directory. Machine sources and tests stay here. Generated outputs and firmware stay outside the repository.

The Mix range changed during development. Existing experimental projects retain the same saved position, so their mix sound will change.

The earlier Bits control occupied the same saved parameter slot. Existing experimental projects retain its saved value as Noise, so reset Noise to zero when loading them.

## Hardware

Run [QA.md](QA.md) on an authorized device build. Host checks and browser playback do not establish device performance or acceptance. Before a catalog submission, follow the SDK hardware profiling guide and include the revision-bound CPU record, including both average and peak. No device operations have been performed.

The source is covered by [LICENSE](LICENSE).

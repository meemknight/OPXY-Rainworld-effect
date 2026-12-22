# Silt

Silt is a stereo OP-XY send effect for sample-rate reduction, signal-dependent digital noise and a compact atmospheric tail. It uses the stock effect page. Its default Mix is zero, so a newly loaded effect passes the input cleanly at a full send.

## Controls

Press an encoder to switch between pages. The stock device page displays normalized values from 0 to 100. Mix reaches its full processed setting at 50 on the device and its effect-only setting at 100. The browser shows Mix from 0 to 200.

| Page | Control | Sound |
| --- | --- | --- |
| 1 | Alias | Level of the extra digital residue; the maximum is twice the previous experimental level |
| 1 | Clock | Residue sample clock, 2–20 kHz, linear |
| 1 | Tone | Crossfades from an octave-down alias layer to the brighter original |
| 1 | Mix | 0 is dry, 100 is the full processed signal, 200 removes the original and lifts the effect layer by up to 20% |
| 2 | Bits | 3–16 bits, increasing clockwise, stepped |
| 2 | Rate | Sample-and-hold clock, 1–44.1 kHz, increasing clockwise |
| 2 | Spread | Level of two slowly moving stereo taps |
| 2 | Reverb | Reverb level and feedback, increasing together |

For an initial Rain World-inspired setting, try Mix 70, Alias 50, Clock 60, Tone 50, Noise 30, Rate 100, Spread 35 and Reverb 45. Clock 60 is approximately 9.2 kHz. This is a starting point for listening, not a reconstruction of a specific track.

The extra layer is the high-frequency residual of a separate sample-and-hold. At low Tone a two-head granular delay shifts this residue down roughly an octave, with a short latency and grain texture. It retains some original signal and is not an isolated alias-only signal. Noise adds an envelope-scaled quantization-error texture to the sample-and-hold path. Zero adds no noise, and the added texture stops with the input. Below 50, Noise emphasizes a dark filtered texture. Above 50 its brighter edge gradually returns. The middle of the range is deliberately audible and higher settings become brighter while the noise layer is limited relative to the input. Spread uses interpolated moving stereo taps. Two input allpasses feed a four-line damped feedback reverb with a slowly moving delay. Reverb and Spread have stronger returns and Reverb has a longer tail. The processed path uses 16-bit internal samples. The output is level-limited, and heavy settings can saturate. It has not yet been tuned by ear or tested on hardware.

Silt mixes dry and wet inside the callback and declares `dryLevel` zero. At a full send, Mix controls the complete blend. Beyond the midpoint the effect-only signal is calculated by subtracting the original input from the processed result. Rate reduction can therefore produce phase cancellation and an effect-only signal may be quiet when every effect is off. At partial send, and with multiple tracks or sends, the stock mixer also affects the result.

## Audition and test

With the SDK beside this folder, run `python ../open-xy/local/silt-audition/launch.py --open`. The local workbench compiles the actual DSP to WebAssembly, includes a synthesized piano phrase, accepts a local audio file and exposes all eight controls. It does not emulate the device mixer or CPU. Restart the launcher after changing the source. If the browser cannot run at 44.1 kHz, clock and delay timing differ.

Run `python ../open-xy/sdk.py test --machine .` with a host C++ compiler. The native module can be checked with `python ../open-xy/sdk.py compile --machine . --out ../silt-builds/compile-NNN` using a fresh output directory. Machine sources and tests stay here. Generated outputs and firmware stay outside the repository.

Clock now covers 2�14 kHz, so saved experimental settings produce a different clock frequency.

The Mix range changed during development. Existing experimental projects retain the same saved position, so their mix sound will change.

The earlier Bits control occupied the same saved parameter slot. Existing experimental projects retain its saved value as Noise, so reset Noise to zero when loading them.

## Hardware

Run [QA.md](QA.md) on an authorized device build. Host checks and browser playback do not establish device performance or acceptance. Before a catalog submission, follow the SDK hardware profiling guide and include the revision-bound CPU record, including both average and peak. No device operations have been performed.

The source is covered by [LICENSE](LICENSE).

# Testing RainWorld on an OP-XY

Checks to run on a device with a firmware that includes RainWorld, from top to bottom, in one project:
each section leaves the project ready for the next. To run only some sections, set up what their first
line says. Host tests (`python ../open-xy-silt-sdk2/sdk.py test --machine .`) don't replace these: they can't hear
the sound or see the screen.

Report a failure with the section, the line and what you saw. A photo of the screen helps.

## Setup

- Build a firmware with the machine ([building firmware](https://github.com/etcetc000/open-xy/blob/staging/docs/build.md#3-add-your-machine))
  and install it.
- Create a new project, **plain**, without RainWorld: give track 1 a stock sound of its own and save it.
  Later steps load it as a project that never had the machine.
- Create another new project, **qa**, for the pass: don't use a project you care about.
- Track 1: a stock synth, with one note on step 1 lasting a whole bar, so it sounds all the time while
  the sequencer plays. Track 15 (a send): RainWorld (Shift + track 15's key, then choose it). Turn track 1's
  send to track 15 up.
- Press play, and leave it playing unless a step says otherwise.

## Firmware basics

- [ ] The OP-XY boots, and stock engines, effects, the sequencer and project save/load work
- [ ] Shift + the track key on tracks 15 and 16 shows `rainworld` once. The old `silt` entry is absent.
      Select the effect on each send and check that its animated page opens.
- [ ] The effect is absent from all other tracks’ lists.

## Its page and controls

- [ ] Alias, Clock, Tone, Mix, Noise, Saturation, Spread and Reverb through their whole ranges, both directions: the sound follows, with no clicks, jumps or
      silence at the ends; the value shown reads in its unit (Hz, ms, %, a name)
- [ ] Fast turns: the value keeps up, no flicker or slowdown
- [ ] Controls with an alternate (an encoder press, a second page): pressing switches, the page shows
      which is active, and each keeps its own value
- [ ] The page while playing and while stopped, and after leaving it and coming back: nothing stale,
      missing or drawn twice
- [ ] With track 1's send at 0 the effect is silent; raising it brings the effect in smoothly
- [ ] With full send, Mix zero is clean, the midpoint contains the complete effect, and maximum removes the original while preserving effect tails; at partial send check the blend
- [ ] Stop the sequencer while a note rings: the effect's tail ends naturally, with no click
- [ ] The same effect on track 16, at the same time as on track 15: each keeps its own values

## Sound

- [ ] With a centered sustained note, turn Alias, Noise, Saturate, Spread and Reverb to 00. Sweep Mix from 00 to 30 to 50 on the device. Listen for buzzing in the quiet tail and repeat at low send levels. At Mix 99 a full send should go silent. Repeat after turning the five layers up and back down.
- [ ] Check the eight-bit bus shift on one loud track, then several tracks feeding the same send. Compare Mix 00 with the unprocessed source at matched volume. Listen for clipping as the sends add up. Repeat at defaults and check a quiet piano decay.
- [ ] At the defaults, alternate loud bright notes with quiet piano chords. Listen for sharp breakup, gain pumping or a sudden jump as Alias reaches zero. Check that the quiet texture returns after the loud notes stop.
- [ ] At Mix 200, compare Spread alone and Reverb alone with the previous build. Listen for excessive dullness on high notes, and check that the room still sounds wide at Mix 70.

- [ ] Alias adds digital grit and Clock changes its pitch and raises its level gently towards maximum; Tone blends in an octave-down alias texture at low settings and brightens it at high settings
- [ ] Sweep Noise from 0 to 100 on a sustained note. Check the original dark range below 50 and the brightening above 50. Stop the input and listen for leaks.
- [ ] Set Alias, Spread and Reverb to zero and Mix to 100. From Noise 100 to 200, listen for a steady note and a fading bright texture. At 150 the grain should have half its peak amplitude. At 200 it should disappear. Jump between 0 and 200 and listen for bursts.
- [ ] With Alias, Spread and Reverb off, play short, separated hits at low and high Noise. Listen for missing attacks and grain leaking into the gaps.
- [ ] Sweep Noise slowly across 50 on a held chord. Check that the brighter edge comes in gradually and the grain stops when the input ends.
- [ ] With Mix at the midpoint and Alias, Noise, Spread and Reverb off, play repeated piano chords. Sweep Saturation through zero, halfway and maximum. Listen for increasing harmonics, rounder attacks and stronger sustain. Repeat at low and high send levels. Check for clicks and confirm that silence stays silent.
- [ ] With Saturation at maximum, set Mix to zero and check the clean stereo input. Return Mix to the midpoint and raise Spread and Reverb. Listen for the saturated texture in the reflections and tail.
- [ ] With Saturation and the other layers off, isolate Alias at browser Mix 200 (device maximum). Check that bass notes leave mostly grit and that a sustained chord has slight motion at intermediate Clock settings.
- [ ] Play a bass note and a high chord together. Raise Spread and Reverb. Listen for a steady bass center, clear early reflections and a darker tail.
- [ ] With Reverb high, play short chords and sweep Spread from 75 to 100 and back. The bright reflections should soften and the tail should come forward slightly. Check for clicks or a change in decay time. Turn Reverb off and confirm only the stereo taps remain.
- [ ] With Spread and Reverb off, pan a source hard left, then hard right. Check that Mix 0 preserves the pan and the midpoint centers either source. Turn up Alias and Noise and check that the texture stays centered.
- [ ] Start with a wide stereo source. Turn off the other layers and raise Mix to maximum. Listen for near silence on both channels. Raise Spread and Reverb separately and confirm each creates stereo from the centered return.
- [ ] Hold a high note with Reverb at maximum and Spread off. Listen for stepping as the pitch moves, then release the note and check that the tail fades smoothly.
- [ ] With Spread high and Reverb off, hold a bright note through a full modulation cycle. Listen for smooth stereo movement without ticks or buzzing, then check the mono sum.
- [ ] Switch Alias and Noise off, then back on. Check for continuous stereo movement and clean filter decay while switching.
- [ ] While playing, sweep Mix from zero through the midpoint to maximum with all layers active and Tone below maximum. Listen for interruptions, especially with both sends loaded.
- [ ] Hold a note with Tone low and Spread up for at least 10 seconds. Turn Alias and Reverb off for a second, then bring them back several times. Listen for clicks, repeated gaps or a burst of an earlier note.
- [ ] With Spread off, send isolated hits into Reverb at 40, 80 and maximum. Check for clear first reflections and a smooth tail that fades to silence without a sustained tone.
- [ ] At Mix 200 in the preview or maximum on the device, turn off Spread, Noise and Alias, set Reverb to 80%. Play a short bright hit. Listen for stereo reflections around 45 ms followed by a darker tail. Turn Reverb off, wait for silence and turn it back on without another hit. Check that no old reflections return.
- [ ] Reset and switch effects with nonzero reverb, checking for stale sound
- [ ] Check quiet and loud input at control extremes for unexpected distortion or jumps

## Full-width display

- [ ] Check that the two parameter rows occupy the top 38 pixels. Press an encoder and sweep all four positions on the second page. Switch back and confirm that the original values return. Watch for any overlap between the labels and the room, including during page changes.
- [ ] With a sustained send, watch several chases. Confirm both figures run in both directions, grip poles and land on the deck edges. Check that the lizard follows the mouse into the same vent, the three pulses travel through the bend and the next route changes. At both minimum and maximum Clock, check for one second of dark vents between the last departure pulse and the first arrival pulse. Rain and scenery should keep moving. Listen for interruptions.
- [ ] Check all four vent grilles at actual size. Look for clipped tails at the top and bottom, and check the rain and reflections across the full width. Sweep Clock, Noise, Spread and Reverb. Confirm a smooth change of pace and following distance and that high jumps stay below the header.
- [ ] With silent input, watch for at least 49 seconds. Check that Chainwell, Drydock, Outfall, Viaduct, Thicket and Dynamo appear in order and wrap around. Each room should hold for seven seconds and fade smoothly into the next over one second. Look for flashes, leftover transparent shapes or fading foreground elements. Dynamo's fan should turn slowly around a fixed hub.
- [ ] In Outfall, set Alias to zero and stop playback. Check that the two streams flow at different rhythms, with spray and foam below the grates. Watch both streams fade with the room. Starting in Outfall in the tester, enable reduced motion and check that the water stops.
- [ ] Sweep Alias while watching the rain. At zero, check for no rain or rain splashes. At halfway, expect about half as many streaks as at maximum. At maximum, check both animals are still easy to follow.
- [ ] Start and stop playback during a fade. The fade should finish smoothly each time, with no change to the background timing. Listen for interruptions during the transition.
- [ ] In the local piano tester, select each starting room during playback. Compare the normal and 1:1 views. Check both edges of the room and the round fan housing. Drag each header column, then click the header to change pages.
- [ ] Stop the input and let the tail decay. The chase and rain should pause even if Reverb still rings. Start playback with reduced motion and check that the room and characters stay fixed.
- [ ] Alternate FX I and FX II with a signal on only one send. Check that the quiet send's animals stay still. Switch tracks and reset the machine, checking for a clean first frame.

## Parameter locks

- [ ] Lock each control on a step (hold the step, turn the knob): it plays on that step, and the page
      shows the lock while the step is held
- [ ] Several locks on one step, and locks on neighbouring steps: each plays as written
- [ ] Clear the locks: the control plays its own value again

## Patterns, scenes and songs

- [ ] Give the track a second pattern with different values: each pattern keeps its own
- [ ] Copy a pattern: the copy holds the same values, and changing one leaves the other alone
- [ ] Switch between the patterns while playing and while stopped: the sound and the page follow at once
- [ ] Make scenes 1 and 2 with the two patterns, and a song of scene 1 then scene 2, looping: each scene
      plays its own values from its first bar, on every pass

Then play scene 1.

## Mute

- [ ] Mute the track (hold aux and press the track's key): it's silent, with no click or tail left behind;
      unmute: it plays as before
- [ ] The same from the mixer
- [ ] Muted in scene 2 only: switching between scenes 1 and 2 mutes and unmutes it

Unmute it everywhere.

## Saving and loading

- [ ] Save **qa**, power off and on, load it: the machine is there with every value as you left it, on
      each pattern
- [ ] Change a value, wait a few seconds and power off without saving: the OP-XY starts normally, and
      **qa** loads as last saved
- [ ] Load **plain**: track 1 has its own sound, nothing of **qa** shows. Load **qa** again: all back
- [ ] While playing, load **plain** and then **qa** again: nothing freezes, no stray values
- [ ] On a build with the previous effect and page numbers, open a copy of a Silt project. Check that the send selects `rainworld` and recalls the eight knob positions.
- [ ] If an SDK 1 Silt project is available, open a copy on the SDK 2 build. Check that the old Rate position now controls Saturation and Noise covers twice its old range. Set Saturation to 0 and halve the old Noise position to compare against full Rate.
- [ ] Add RainWorld to a new track. Check that Alias and Tone start halfway up, Mix at 35% of its travel (70 in the preview), Clock, Spread and Reverb at 40%, Noise and Saturation both at zero. Reload a saved project and check that its own settings remain in place.
- [ ] On a firmware without RainWorld, open **qa**: it loads, and the rest of the project plays

## CPU

- [ ] On the same busy project that previously glitched, compare late blocks and repeated or dropped audio blocks with the same tracks and levels. Use `python sdk.py profile late --watch 60 --no-reset` during playback on a profiling build. Check the defaults and a heavy patch with Noise and Saturation active.
- [ ] The isolated callback benchmark excludes the SDK input and output shifts. Check live playback as well as mean and peak for this commit.

- [ ] Follow [hardware profiling](https://github.com/etcetc000/open-xy/blob/staging/docs/profiling.md):
      a profiling build from committed source, every required workload collected, and the readout
      kept with the commit it measured
- [ ] Run `sdk.py profile report`: inspect both average CPU (`block_percent`) and worst observed block
      CPU (`peak_percent`), and the workload that produced the spike; a heaviest-setting average is not a peak
- [ ] Also try loud stereo with Mix 200, Clock 47, Tone 0, Noise 100 and the other controls at maximum. Repeat at Clock 100, Tone 99, Noise 150 and Saturation at maximum. Check for dropouts and compare against a centered mono send on a fresh instance.
- [ ] Try all eight controls at maximum. Then keep the others high and set Tone to 99%, Mix just above the midpoint and Noise to half travel. Listen for dropouts on loud stereo input.
- [ ] Before submitting, copy the complete generated `cpu` member into the catalog entry; resolve clipped
      or invalid peaks rather than omitting them. Hardware evidence still pending means submission is not ready

## In the builder

Once the machine's catalog entry is merged and released (the beta site from `staging`, open-xy.com from
`main`; see [submitting a machine](https://github.com/etcetc000/open-xy/blob/staging/docs/catalog.md#submit-a-machine)):

- [ ] The machine list shows RainWorld as Community, with its name, maintainer and the description from `machine.json`
- [ ] Filtering by its kind (effects) lists it, and filtering by the other kinds doesn't
- [ ] Searching its name, and each of its keywords, finds it; its details panel lists its keywords, and
      clicking one lists it among that keyword's machines
- [ ] Choosing it builds a firmware that includes it, and that firmware passes
      [Firmware basics](#firmware-basics)

## Known limits

Not failures, but worth confirming they haven't changed. List what the machine can't do yet, and stock
behaviour that looks like a bug but isn't.

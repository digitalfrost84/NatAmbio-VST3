# NatAmbio tuning guide

NatAmbio's factory settings target a familiar 60-degree stereo triangle. For a
dedicated [Ambiophonics/PanAmbio](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/README.md#1-a-specific-loudspeaker-arrangement)
setup, bring the two speakers closer together than normal stereo. Around 40
degrees between them is a useful starting point. This VST3 supports either
arrangement: **AZIMUTH** is simply the angle from straight ahead to either
speaker—20 degrees when the speakers are 40 degrees apart.

Crosstalk cancellation responds to loudspeaker angle, room reflections, speaker
response, listening distance, head position, and the listener's anatomy. Tune
at the normal listening position and compare at matched loudness.

## Factory starting point

| Control | Factory value | Purpose |
| --- | ---: | --- |
| Output Trim | -3 dB | Leaves practical output headroom. |
| Front Gain | 0 dB | Preserves a neutral NAE front balance. |
| Ambience Gain | 0 dB | Preserves a neutral NAE ambience balance. |
| Window Blocks | 5 | Uses five consecutive NAE analysis blocks, matching the upstream default. |
| XTC Azimuth | 30 degrees | Represents either speaker at +/-30 degrees in a conventional 60-degree stereo triangle. |
| XTC ITD | 260 us | Population-informed ITD corresponding approximately to 30 degrees. |
| XTC ILD Gain | -14 dB | Balances spatial widening and tonal neutrality. |
| XTC ILD Alpha | 1.8 | Upstream's empirically preferred spectral-shape value. |
| Bass Rolloff | 200 Hz | Reduces low-frequency cancellation where rooms and speakers make it least predictable. |

Output Trim and Bypass are in the technical view opened with the centre
chevron. Use Output Trim to match the processed level to the dry signal, then
use Bypass for a fair comparison at the same perceived loudness.

## NAE Window Blocks

**WINDOW BLOCKS** controls the time span used to estimate the NAE principal
components. Upstream NatAmbio calls this setting `steps_length` and defines it
as a number of consecutive JACK buffer periods. NatAmbio VST3 preserves that
block-count meaning: the factory value of 5 analyses five consecutive internal
NAE blocks derived from the block size announced by the host.

The approximate window duration is:

`Window Blocks x host buffer size / sample rate`

For example, at 48 kHz the factory value of 5 produces these analysis windows:

| Host buffer | Approximate window |
| ---: | ---: |
| 128 samples | 13.3 ms |
| 250 samples | 26.0 ms |
| 480 samples | 50.0 ms |
| 500 samples | 52.1 ms |
| 1024 samples | 106.7 ms |

Upstream describes 5 blocks with periods around 250 or 500 samples as
reasonable operating points. Start at **5**. Use **3-4** for quicker tracking
at the cost of a less stable PCA estimate, or **6-8** for a steadier estimate
with slower adaptation and greater latency. Values **1-2** and **9-20** are
available for advanced use rather than being upstream recommendations.

Window Blocks does not change the host's audio buffer and does not control XTC
strength. A larger host buffer already makes the same block count cover more
time, so settings need not transfer identically between hosts with different
buffer configurations. NatAmbio assembles fixed NAE frames when a host delivers
irregular callbacks; the technical view's **BLOCK** readout shows the most
recent callback size and is therefore an indication, not necessarily the exact
configured NAE frame size.

The 30-degree default represents a familiar equilateral stereo layout: 30
degrees left and right of the centre line, or 60 degrees between speakers. For a
closer Ambiophonics/PanAmbio-style arrangement, set **AZIMUTH** to the angle
from straight ahead to either speaker and retune ITD. For example, speakers 40
degrees apart use a 20-degree Azimuth.

## XTC ILD Gain: the principal strength control

XTC ILD Gain is one of the most consequential controls in NatAmbio. It models
the level attenuation from a loudspeaker to the opposite ear and therefore
strongly affects the energy of the generated cancellation filters.

- Move toward **-10 dB** for stronger cancellation and potentially greater
  spatial widening. This can also increase tonal coloration and sensitivity to
  room reflections, seating position, and head movement.
- Move toward **-18 dB** for gentler cancellation, greater tonal neutrality,
  and better tolerance of room and seating variation. The spatial effect
  becomes more subtle.
- Begin at **-14 dB**. Change it in 0.5 or 1 dB steps and compare at matched
  playback level. Stop when additional widening begins to alter timbre,
  weaken centre focus, or make the result unstable with small head movements.

The minus sign displayed by the editor denotes attenuation: -10 dB is a
stronger XTC setting than -18 dB.

## Recommended tuning order

1. **Arrange the listening position.** Sit centred between matched speakers at
   the normal listening distance. Strong early reflections reduce the useful
   XTC region.
2. **Set Azimuth.** Measure the angle from the centre line to one speaker. The
   control is the half-angle, so a standard 60-degree stereo triangle is 30
   degrees, not 60 degrees.
3. **Set ITD.** Use a value appropriate to that azimuth. At the factory
   30-degree geometry, start at 260 us. Adjust only after the geometry is
   correct, listening for stable focus and natural width.
4. **Tune ILD Gain.** Start at -14 dB. Move toward -10 dB for more effect or
   toward -18 dB for less coloration and greater robustness.
5. **Refine ILD Alpha.** Start at 1.8 and adjust after ITD and ILD Gain. It
   alters the frequency-dependent ILD model and can affect treble character.
6. **Keep Bass Rolloff at 200 Hz** unless measurements justify a change. XTC at
   low frequencies interacts strongly with room modes and loudspeaker response.
7. **Adjust NAE to taste last.** Set XTC geometry first, then use Front Gain and
   Ambience Gain to balance the measured primary and secondary components.

Use bypass frequently and level-match comparisons. Choose the strongest setting
that retains natural timbre, stable centre focus, and comfortable tolerance of
normal head movement.

## Technical basis

Upstream NatAmbio derives its ITD and ILD models from averages across the
HUTUBS, RIEC, BiLi, CIPIC, and ARI HRTF databases. Its documented long-term
domestic example uses 20 degrees, 180 us, 10 dB ILD attenuation, and alpha 1.8.
The author reports that increasing ILD attenuation by roughly 4 dB beyond the
natural HRTF estimate reduced coloration in the documented system.

For a 30-degree conventional layout, the upstream population-average model
gives approximately 262 us ITD and 9.9 dB natural ILD. NatAmbio VST3 rounds the
ITD to 260 us and uses 14 dB ILD attenuation, following the upstream
coloration-reduction guidance.

References:

- [Upstream configuration reference](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/README.CONFIG)
- [Upstream NAE technical description](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/nae/nae_en.md)
- [Upstream XTC design article](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/xtc/xtc_filters_en.md)
- [Upstream XTC listening and measurement tools](https://github.com/raul-fernandez-ortega/natambio/tree/main/tools/testing_XTC)

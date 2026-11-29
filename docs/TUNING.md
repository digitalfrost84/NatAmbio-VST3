# NatAmbio Tuning Guide

NatAmbio ships with conservative defaults for a standard 60-degree stereo
triangle. If you have a closer
[Ambiophonics / PanAmbio](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/README.md#1-a-specific-loudspeaker-arrangement)
speaker setup — around 40 degrees between speakers is a common starting point —
that works just as well. **AZIMUTH** is always the half-angle from straight
ahead to one speaker, so 40 degrees between speakers means `20°` here.

How well crosstalk cancellation works depends heavily on speaker angle, early
room reflections, listening distance, and your own head geometry. Sit in your
normal listening spot while tuning, and always level-match when comparing with
Bypass.

## Controls and defaults

| Control | Default | What it does |
| --- | ---: | --- |
| **OUTPUT TRIM** | `-3.0 dB` | Processed-path gain (before bypass blend). Leaves headroom and lets you level-match against Bypass. |
| **FRONT** | `0.0 dB` | Gain for the extracted NAE front (principal) component (`-6` to `+6 dB`, `0.5 dB` steps). |
| **AMBIENCE** | `0.0 dB` | Gain for the extracted NAE ambience (secondary/side) component (`-6` to `+6 dB`, `0.5 dB` steps). |
| **FRONT BALANCE** *(VST3 only)* | `C` (`0.0 dB`) | Tilts only the extracted front component left or right **before** XTC (`±3.0 dB` in `0.1 dB` steps). |
| **AMB BALANCE** *(VST3 only)* | `C` (`0.0 dB`) | Tilts only the extracted ambience component left or right **before** XTC (`±6.0 dB` in `0.1 dB` steps). |
| **WINDOW BLOCKS** | `5` | Number of consecutive NAE analysis blocks (`1–20`), matching upstream's `steps_length`. |
| **ILD GAIN** (`ILD GAIN L`) | `-14.0 dB` | Main XTC strength control: modelled contralateral ear attenuation (`-20` to `-3 dB`, `0.5 dB` steps). |
| **AZIMUTH** | `30°` | Half-angle from straight ahead to either speaker (`10°–30°`). |
| **ITD** (`ITD L`) | `260 µs` | Interaural time delay for the speaker geometry (`80–300 µs`, `5 µs` steps). |
| **ILD ALPHA** | `1.80` | Spectral slope exponent of the frequency-dependent ILD curve (`1.0–2.5`). |
| **BASS ROLLOFF** *(VST3 only)* | `200 Hz` | Corner frequency below which XTC rolls off at 6 dB/octave (`60–500 Hz`). |
| **ASYM** | `off` | Enables upstream `xtc_asym`: splits **ILD GAIN** and **ITD** into independent **L** and **R** pairs. |
| **ILD GAIN R / ITD R** | `-14.0 dB` / `260 µs` | Right-channel XTC parameters; only visible and active when **ASYM** is on. |
| **SYM** *(VST3 only)* | `off` | A/B compare switch for asymmetric tunings. Temporarily switches both speakers to the gentler side's ILD/ITD and centres both balances, dimming inactive controls without changing stored values. |

**OUTPUT TRIM** and **BYPASS** live in the top bar of the expanded view (click
the chevron on the right edge of the panel). Match loudness with Output Trim
first so Bypass comparisons aren't skewed by volume differences.

## ASYM vs. SYM

Because **SYM** and **ASYM** sit side by side in the XTC header, it is easy to
mistake them for opposite halves of a mode selector. They do different jobs:

- **ASYM** *(upstream `lib/xtc_asym.c`)* is the actual **mode switch**. With
  **ASYM** off, XTC runs in normal symmetric mode — both channels share a
  single **ILD GAIN** and **ITD**. Turn **ASYM** on when the two sides of your
  room behave differently (for example, a wall close to one side and open space
  beside the other). The sliders split into **L** and **R** pairs (**ILD GAIN
  L/R**, **ITD L/R**) so each side can be tuned independently.
- **SYM** *(VST3 extension)* is a **temporary A/B audition switch**, not a mode
  you leave on permanently. Turning **SYM** on lets you hear what a plain
  symmetric setup would sound like without losing any of your stored values:
  1. If **ASYM** is on, both channels fall back to the **gentler side's**
     **ILD GAIN** and **ITD** (the side with the larger attenuation, i.e. more
     negative `ILD GAIN` — e.g. `-20 dB` rather than `-17 dB`; on a tie, **L**
     wins). That gentler side is usually the ceiling you would be limited to in
     a symmetric setup, so it makes a fair reference.
  2. **FRONT BALANCE** and **AMB BALANCE** temporarily centre (`C` / `0.0 dB`)
     in the exact audio block where the symmetric filter set starts crossfading
     in, so balances and filters never drift out of sync during the switch.
  3. Every control that is temporarily out of effect (**FRONT BALANCE**, **AMB
     BALANCE**, and — when **ASYM** is on — the **ASYM** switch and the
     stronger side's sliders) dims in the UI while remaining editable.
  4. **SYM** also works with **ASYM** off if you only want to A/B your **FRONT
     BALANCE** / **AMB BALANCE** trims against centred `0.0 dB`.

Switch **SYM** back off and your stored asymmetric and balance settings return
immediately.

## Front Balance and Ambience Balance (VST3 extensions)

Neither **FRONT BALANCE** nor **AMB BALANCE** is part of upstream NatAmbio —
they are optional pre-XTC trims meant to work alongside **ASYM** (or on their
own, and they can also be combined with normal post-plug-in speaker balance in
your host or preamp).

Upstream `xtc_asym` includes a post-XTC channel gain (`b`) for overall speaker
level balance; in a VST3 chain, your host or preamp already covers that stage.
Adding two separate trims **between NAE and XTC** gives you a complementary
lever:

```text
Input ─▶ NAE (extract Front + Ambience) ─▶ Front Balance / Amb Balance ─▶ XTC ─▶ Output Trim
```

Sitting right after NAE extraction and before XTC lets you adjust the extracted
front and ambience components independently while leaving the XTC filters
untouched.

![NatAmbio editor in ASYM mode showing separate left/right ILD Gain and ITD controls alongside Front Balance and Ambience Balance](../Assets/Screenshots/natambio-asym.png)

How both sliders behave:

- **Attenuation-only:** Moving a slider toward `R` turns down the **left** side
  of that component (shifting its image right); moving toward `L` turns down
  the **right** side. Neither control ever boosts, and at `C` (`0.0 dB`) NAE
  output is bit-identical to upstream.
- **FRONT BALANCE (`±3.0 dB`, `0.1 dB` steps):** Only touches the extracted
  principal (front) component. Reach for this when a voice or centre instrument
  drifts slightly left or right — most commonly after setting different
  `ILD GAIN L` and `ILD GAIN R` values in **ASYM** mode, or when one speaker is
  closer to a wall. Usually `0.2` to `0.5 dB` is all it takes to lock the
  centre back in without disturbing the surrounding ambience.
- **AMB BALANCE (`±6.0 dB`, `0.1 dB` steps):** Only touches the extracted
  secondary (ambience/side) component. Use it sparingly at the end of a tuning
  if one side of the room still feels noticeably more reflective or open than
  the other. Pushing it too far stops sounding like room correction and starts
  feeling like a plain L/R channel imbalance.
- **Interaction with SYM:** When you flip **SYM** on to audition the symmetric
  baseline, both balances automatically centre in the exact block where the
  symmetric XTC filters crossfade in. Both sliders dim to show they are
  temporarily out of effect, and your values return as soon as you switch
  **SYM** back off.

## ILD Gain: the main XTC strength control

**ILD GAIN** models how much quieter a speaker is at the opposite ear, which
directly controls how hard the cancellation filters work. Note that the minus
sign means attenuation, so **`-10 dB` is stronger cancellation than `-18 dB`**.

- **Toward `-10 dB`:** Stronger cancellation and a wider stage, but more
  sensitive to tonal coloration, room reflections, and head movement.
- **Toward `-18 dB`:** Gentler cancellation, cleaner timbre, and a wider, more
  forgiving sweet spot, with a more subtle spatial effect.

Start at **`-14.0 dB`** and nudge it in `0.5` or `1.0 dB` steps. Stop as soon
as extra width starts colouring vocals, softening centre focus, or collapsing
when you turn your head slightly.

## NAE Window Blocks

**WINDOW BLOCKS** sets how many consecutive analysis blocks NAE uses to build
its Mid/Side covariance matrix (upstream calls this `steps_length`). The
factory value of `5` matches upstream.

Roughly speaking, the analysis window lasts:

```text
Window Blocks × host buffer size / sample rate
```

At 48 kHz with `WINDOW BLOCKS = 5`:

| Host buffer | Approx. window |
| ---: | ---: |
| 128 samples | 13.3 ms |
| 250 samples | 26.0 ms |
| 480 samples | 50.0 ms |
| 500 samples | 52.1 ms |
| 1024 samples | 106.7 ms |

Upstream treats 5 blocks at ~250–500 samples as the sweet spot. Start at **5**:
try **3–4** if you want faster tracking (at the cost of a slightly jumpier PCA
estimate), or **6–8** for steadier behaviour with more latency. Values `1–2`
and `9–20` are there for experimentation rather than everyday use.

Keep in mind that Window Blocks does not change your host's buffer size and has
nothing to do with XTC strength. Because larger host buffers already cover more
time per block, the same number won't behave identically across two hosts with
different buffer sizes. When a host sends irregular callback sizes, NatAmbio
reframes audio into fixed internal NAE blocks; the **BLOCK** readout in the
technical header shows the last callback size, not necessarily the internal NAE
frame size.

## Step-by-step tuning order

1. **Get your seating right first.** Sit centred between matched speakers at
   your normal listening distance. Strong early side reflections eat directly
   into the XTC sweet spot.
2. **Set AZIMUTH.** Measure the angle from straight ahead to *one* speaker
   (half of the total angle between speakers: `30°` for a 60° triangle, `20°`
   for a 40° PanAmbio setup).
3. **Set ITD.** Start at `260 µs` for `30°` (or around `180 µs` for `20°`).
   Only tweak ITD after Azimuth is right, listening for a tight phantom centre
   and believable width.
4. **Dial in ILD GAIN.** Start at `-14.0 dB`. Push toward `-10 dB` for more
   width or pull back toward `-18 dB` if timbre shifts or the sweet spot feels
   too tight.
5. **Tweak ILD ALPHA if needed.** Leave it at `1.80` until ITD and ILD Gain
   feel right; it shapes the frequency-dependent ILD curve and mostly affects
   upper-mid and treble character.
6. **Leave BASS ROLLOFF at `200 Hz`** unless measurements give you a reason to
   move it. Low-frequency XTC fights room modes and speaker directivity.
7. **Set FRONT and AMBIENCE gains last.** Once XTC is happy, adjust NAE gains
   to taste.
8. **If your room is asymmetric: ASYM, Front/Amb Balance, and SYM.**
   - Turn on **ASYM** if one side of the soundstage opens up cleanly while the
     other feels held back or collapses early — a typical sign of unequal early
     reflections (e.g. a nearby side wall on one side only). Start with your
     symmetric **ILD GAIN** and **ITD** copied to both **L** and **R**.
   - Keep **ITD L** and **ITD R** equal if the speakers themselves are placed
     symmetrically; room reflections don't change the speaker geometry.
   - Remember which way **ILD GAIN** works: **more negative** (`-14 → -18 dB`)
     means **weaker/gentler** cancellation, **less negative** (`-14 → -10 dB`)
     means **stronger** cancellation. Overshooting cancellation on a reflective
     side causes the image on that side to collapse instead of widening, so
     back off cancellation (more negative **ILD GAIN**) on the side that breaks
     up first, and push the cleaner side stronger (less negative **ILD GAIN**)
     until both sides feel equally wide and stable.
   - If the ILD difference pulls the phantom centre off-axis, nudge **FRONT
     BALANCE** in `0.1 dB` steps until vocals snap back to centre.
   - Only if one side's ambience still feels lopsided, add a small trim on
     **AMB BALANCE**.
   - Toggle **SYM** to verify that your asymmetric setup actually sounds better
     than running both channels symmetrically at the gentler side's settings.

Toggle **BYPASS** often and keep playback levels matched. The best setting is
the strongest XTC that still sounds natural in tone, keeps a rock-solid centre,
and survives normal head movement.

## Where the default numbers come from

Upstream NatAmbio derives its ITD/ILD model by averaging five HRTF databases
(HUTUBS, RIEC, BiLi, CIPIC, and ARI). Upstream's own domestic reference setup
uses `20°`, `180 µs`, `10 dB` ILD attenuation, and `alpha = 1.8`, noting that
backing off ILD attenuation by roughly 4 dB past the bare HRTF value cut down
coloration in a real room.

At `30°`, that population model lands near `262 µs` ITD and `9.9 dB` natural
ILD. NatAmbio VST3 rounds ITD to `260 µs` and adds the same ~4 dB margin to
start at **`-14.0 dB`**.

Upstream references:

- [Configuration reference](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/README.CONFIG)
- [NAE technical description](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/nae/nae_en.md)
- [XTC filter design article](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/xtc/xtc_filters_en.md)
- [Asymmetric XTC technical note](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/xtc/xtc_no_simetrico_en.md)
- [XTC parametrization and tuning method](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/xtc/XTC_parametrization_en.md#a-proposed-tuning-method-for-natambio-xtc)
- [XTC listening and measurement tools](https://github.com/raul-fernandez-ortega/natambio/tree/main/tools/testing_XTC)

# Visualization & Technical View

NatAmbio opens in a compact control view. Clicking the chevron on the right edge
expands the technical view, revealing the **NAE PCA FIELD**, Output Trim,
Bypass, and live system readouts. Collapsing it again leaves the control layout
untouched.

![NatAmbio editor with the NAE PCA field expanded](../Assets/Screenshots/natambio-expanded.png)

The canvas layers three separate things on top of each other:

| Layer | Source | What you see |
| --- | --- | --- |
| Configured XTC geometry | Azimuth, ITD, ILD Gain, and ILD Alpha | Speaker icons, grey spokes, and red curves with dots |
| Measured NAE analysis | Live Mid/Side covariance & PCA from NAE | Red density cloud and thin direction line from the listener |
| Measured final output | Stereo signal leaving the plug-in | Soft glow (halos) behind the left and right speaker icons |

Treat this as an audio instrument, not a room measurement or a literal map of
where phantom sources sit in your room. Actual acoustic cancellation still has
to be judged by ear or with a microphone at the listening position.

## Header controls and status readouts

Visible whenever the technical view is open:

| Element | What it shows / does |
| --- | --- |
| **OUTPUT TRIM** | Processed-path gain (applied before Bypass crossfading), handy for level-matching processed vs. dry audio. |
| **BYPASS** | Wired to the host's plug-in bypass parameter. Crossfades cleanly to the latency-aligned dry signal while keeping NAE and XTC warm. |
| **CPU** | Smoothed processing load as a fraction of the audio block's time budget. |
| **SR** | Active sample rate. An offline editor-only instance falls back to `48.0 kHz`. |
| **BLOCK** | Size in samples of the most recent host callback (or internal chunk). |
| **XRUN** | Number of blocks that overran their audio-time budget. Click to reset. |
| **OVR** | Peak level after Output Trim and before Bypass blending. Latches at `0 dBFS` or above; click the readout or meter to clear it. |
| **RESPONSE** | Visual smoothing time for the PCA cloud (`0–600 ms`). Strictly visual — no effect on audio or latency. |

## Reading the NAE PCA field

### Background grid

The faint 180-degree semicircle is fixed to the editor window. Changing
**AZIMUTH** moves only the speaker overlay; the listener reticle stays anchored
at the centre.

### XTC parameter overlay

The two speaker icons follow **AZIMUTH**, linked to the listener by grey spokes.
The red curves and dots are visual shorthand for the active XTC settings:

- **ILD ALPHA** changes curve bend and line weight.
- **ITD** changes dot spacing along the curve.
- **ILD GAIN** changes dot visibility according to the configured attenuation.

They reflect your filter settings, not measured in-room cancellation.

### Live PCA cloud

NAE computes a 2×2 covariance matrix over its sliding Mid/Side window. The red
cloud renders that matrix's principal axis and spread, time-aligned to the
plug-in output:

- A narrow, stretched cloud means most energy sits along one dominant Mid/Side
  axis; a rounder cloud means energy is spread more evenly across both axes.
- The tilt follows the dominant axis — left- or right-heavy material leans
  toward that side.
- A short trail of recent frames gives subtle motion persistence without
  turning into ghost outlines.
- Reach is normalized and independent of output level or speaker angle, so it
  doesn't indicate loudness or perceived source distance.

The thin red line extending from the listener reticle points along the same
principal direction and fades out whenever PCA confidence is too low to call a
stable direction.

### Speaker halos

The glow behind each speaker icon tracks short-term RMS on the left and right
channels actually returned to the host. Unlike the normalized PCA cloud, the
halos reflect real output level and L/R balance.

## RESPONSE and RAW

**RESPONSE** goes from `0` to `600 ms` in `10 ms` steps (default `300 ms`;
double-click to reset). At `0 ms` it switches to **RAW**, showing output-aligned
PCA geometry with no extra visual damping. The speaker halos keep their own
meter ballistics either way.

`RESPONSE` is saved with the plug-in state as a UI preference, not as a host
automation parameter.

When **BYPASS** is engaged, the PCA cloud keeps tracking the warm processed path
while the speaker halos switch to the latency-aligned dry signal going to the
host.

## Offline behaviour and Windows shared telemetry

Without live audio, the configured speaker geometry stays visible while the PCA
cloud, direction cue, and halos fade out once telemetry goes stale.

On Windows, hosts that run audio processing and the plug-in editor in separate
processes can still show live visuals: NatAmbio passes compact fixed-size
telemetry snapshots through plug-in-owned shared memory (read-only on the editor
side, writer-owned lease on the audio side). macOS and Linux use the in-process
path. Snapshots only carry metering/PCA numbers and counters — never raw audio
or parameter state.

# NatAmbio VST3 visualization

NatAmbio opens in a compact sound-control view. The centre chevron opens the
technical view, which adds the live **NAE PCA FIELD**, Output Trim, Bypass, and
system readouts. Closing it returns to the same compact controls without moving
or changing them.

![NatAmbio editor with the NAE PCA field expanded](../Assets/Screenshots/natambio-expanded.png)

The field combines three kinds of information on one canvas:

| Layer | Driven by | Visible elements |
| --- | --- | --- |
| Configured XTC geometry | Azimuth, ITD, ILD Gain, and ILD Alpha | Speaker markers, grey spokes, and red cancellation curves with dots |
| Measured NAE analysis | The Mid/Side covariance and PCA state used by NAE | Red density cloud and the fine listener-facing direction cue |
| Measured final output | The stereo signal returned to the host | Left and right speaker halos |

The display is an audio instrument, not a room measurement or a literal source
position map. Loudspeaker response, room reflections, and listening-position
performance must be measured separately.

## Technical controls and status

These controls and readouts appear only while the technical view is open:

| Element | Meaning |
| --- | --- |
| **BYPASS** | Uses the same plug-in bypass parameter exposed to the host. It crossfades between the processed output and the latency-aligned dry path while NAE and XTC remain warm. |
| **OUTPUT TRIM** | Gain applied to the processed path before bypass blending. Use it to level-match processed and dry playback. |
| **CPU** | Smoothed processing load relative to the audio-time budget of each block. |
| **SR** | Current processing sample rate. An offline control instance may show the 48.0 kHz fallback. |
| **BLOCK** | Most recently processed block or internal chunk size in samples. |
| **XRUN** | Count of blocks whose measured processing time exceeded their audio-time budget. Click the readout to reset it. |
| **OVR** | Peak of the processed path after Output Trim and before bypass blending. A peak at or above 0 dBFS latches the marker; click the value or meter to clear it. |
| **RESPONSE** | Visual settling time for the PCA geometry. It does not change audio processing or latency. |

## Reading the NAE PCA field

### Fixed reference lattice

The faint half-circle is a fixed 180-degree, editor-relative reference. It does
not rotate or resize when XTC Azimuth changes. The listener reticle remains at
its centre while the configured speaker overlay moves independently.

### Configured XTC overlay

The two black speaker markers follow the configured **AZIMUTH**. Grey spokes
connect them to the listener. The red curves are compact parameter glyphs:

- **ILD ALPHA** changes their bend and stroke weight.
- **ITD** changes the marker spacing along the curves.
- **ILD GAIN** changes marker visibility according to the configured
  attenuation.

These graphics summarize the filter settings. They do not claim to show the
acoustic cancellation achieved at the listening position.

### Measured PCA density

NAE forms a covariance matrix over its trailing Mid/Side analysis window. The
red cloud presents its principal direction and axis ratio on the plug-in output
timeline:

- An elongated cloud indicates that most covariance energy lies on one
  principal axis. A rounder cloud means the two axes carry more similar energy.
- The cloud direction follows the principal Mid/Side axis. Left- and
  right-heavy material lean to their corresponding side.
- Current telemetry dominates the image. A few real older frames add subtle
  motion persistence without creating separate contours.
- Its reach is fixed and independent of output level or configured speaker
  angle. It does not represent perceived source distance.

The fine red cue leaving the listener reticle shows the same principal
direction separately. It fades when PCA confidence is too low to support a
stable direction.

### Output halos

The glow behind each speaker marker follows short-term RMS in the corresponding
channel of the final stereo signal returned to the host. These halos show level
and left/right balance; they are separate from the level-independent PCA cloud.

## RESPONSE and RAW

**RESPONSE** ranges from 0 to 600 ms in 10 ms steps. The default is 300 ms, and
double-clicking restores it. At 0 ms the readout shows **RAW**, presenting the
output-aligned PCA direction and shape without extra response smoothing. The
speaker halos retain their own meter ballistics.

RESPONSE is stored with plug-in state as an editor preference and is not a host
automation parameter.

During full bypass, the PCA analysis continues to follow the warm processed
path, while the speaker halos follow the latency-aligned dry signal returned to
the host.

## Offline and stale-data behaviour

Configured speaker geometry remains visible without live audio. The PCA cloud,
direction cue, and output halos require fresh telemetry and fade or clear when
the matching audio stream becomes stale.

On Windows, NatAmbio can carry its fixed-size telemetry snapshots between
separate audio and editor processes through plug-in-owned shared memory. Other
platforms use the in-process path. Telemetry contains measurements and counters,
not raw audio or parameter state.

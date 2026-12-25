# Squeaky Clean (ECHOSCAPE): 8-band look-ahead gate for MPC standalone

Cleans recordings and loops: cymbal ring under a drum loop, low rumble trails, buzz on a fading guitar note, room noise between hits.

- **Bands:** 8 bands (Sub, Bass, Low Mid, Mid, Hi Mid, Presence, Bright, Air) with crossovers from 90 Hz to 5.6 kHz. The split reconstructs perfectly: with every gate open, the output equals the input, delayed by 5 ms.
- **Look-ahead:** detection runs 5 ms ahead of the audio, so gates open just before a hit and transients stay intact.
- **Modes:**
  - **Manual:** your threshold.
  - **Noise Gate / Transients / Bleach:** the threshold is set automatically from each band's measured noise floor. Bleach is hard, full-depth gating.
- **Band trims and Solo:** per-band threshold offsets, and solo switches to hear single bands.
- **Invert:** outputs only what was removed. **Keep** blends the removed part back in.
- **Latency:** 221 samples, reported to the MPC.

Pages: **CLEAN** and **BANDS**. Seven built-in programs.

Tested on drum hits over a noise floor:

| Mode | Noise between hits |
|---|---|
| Noise Gate | −10 dB |
| Transients | −20 dB |
| Bleach | −18 dB |

The hits themselves are unchanged. All gates open reproduces the input exactly, and gated + removed adds up to exactly the input.

CPU: about 0.5% of a desktop core.

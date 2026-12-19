# Tater Tube menu sounds

These original, synthesized interface sounds use the same license as Tater Tube.

- `sunset-arcade` (default) uses electric piano tones and soft key taps
- `channel-03` uses mechanical TV switches and broadcast chimes
- `star-cadet` uses bright arcade tones

The original three packs can be regenerated with `tools/generate-menu-sounds.sh`.

- `soft-touch`: warm, restrained VCR transport buttons
- `rental-night`: crisp rental-era front-panel beeps and shuttle mechanics
- `haunted-tape`: worn heads, pitch flutter, and cassette noise

Each pack contains `move.wav`, `page.wav`, `back.wav`, and `select.wav`.
The boot and restart sounds always come from `assets/audio/startup/sunset-arcade/`.

The optional Game Center sound is shared across packs. Regenerate
`dial-up.wav` with `python3 tools/generate-dial-up.py`.

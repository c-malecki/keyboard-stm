Since you already have 8 switches triggering C4–C5, you have crossed the hardest embedded audio hurdle: real-time hardware I/O. From here, building out a playable DSP synthesizer follows a clear, sequential path from basic amplitude control to harmonic shaping and performance reliability.

Sequential Roadmap & Key DSP Terms


1. Eliminating Clicks & Controlling Dynamics

• Zero-Crossing & Discontinuities: Turning an oscillator immediately on or off cuts the waveform mid-cycle, creating an audible broadband "click" or "pop."
• ADSR Envelope Generator: A state machine (IDLE, ATTACK, DECAY, SUSTAIN, RELEASE) that outputs a smooth 0.0 to 1.0 gain multiplier per sample. Start with a simple AR (Attack-Release) ramp before adding Decay and Sustain.
• Control Rate vs. Audio Rate: Updating button states and envelope triggers every 1–5 ms (Control Rate) saves CPU cycles, while multiplying the envelope value into the oscillator happens on every single sample (Audio Rate, 48 kHz).

2. Polyphony & Voice Management

• Voice Allocation: A small manager that maps incoming button presses to an array of Voice structs rather than tying Switch 1 strictly to Voice 1.
• Voice Stealing: Logic that decides what happens when 5 keys are pressed on a 4-voice synth (typically stealing the oldest active voice or the quietest voice currently in its RELEASE stage).
• Headroom & Gain Staging: Dividing summed voices (e.g., mix * 0.25f) or using a Soft Clipper (like tanhf(mix)) so chords don't harsh-clip at the 16-bit integer boundary.

3. Waveform Generation & Aliasing

• Band-Limited Wavetables (Mipmapping): A naive math-generated sawtooth or square wave contains infinite harmonics. Above the Nyquist Frequency (24 kHz at a 48 kHz sample rate), high harmonics reflect back down as harsh, metallic aliasing noise. Storing different wavetables for different octave ranges strips out harmonics above 24 kHz before playback.
• PolyBLEP (Polynomial Band-Limited Step): An alternative to mipmapped wavetables that smooths out the sharp vertical edges of square and sawtooth waves in real time using simple polynomial math.

4. Subtractive Filtering

• Biquad Filter (IIR): A two-pole, two-zero Infinite Impulse Response filter defined by a 5-coefficient difference equation (b₀, b₁, b₂, a₁, a₂). Great for fixed low-pass, high-pass, or band-pass filtering.
• State Variable Filter (SVF): A filter topology (such as the Cytomic / Andrew Simper SVF) that stays stable even when you modulate cutoff frequency and resonance rapidly—ideal if you later connect a potentiometer or envelope to sweep the filter.
• Cutoff Frequency (\(f_{c}\)) & Resonance (Q): Cutoff determines where harmonics begin attenuating; resonance boosts frequencies right at the cutoff point to create classic synth "squelch."

5. Real-Time Performance Profiling

• DWT Cycle Counter (DWT->CYCCNT): An ARM Cortex-M4 hardware register that counts exact CPU clock ticks. Wrapping your Audio_ProcessBlock() function in cycle reads lets you verify you are safely below your Worst-Case Cycle Budget (for 64 frames at 48 kHz and 153.6 MHz, your hard deadline is 204,800 cycles).
• Denormal Numbers: Tiny floating-point values near zero (common in decaying filters and envelopes) that can cause huge CPU slowdowns if not flushed to zero (-ffast-math or adding a tiny DC offset like 1e-18f).

Recommended Reference & Learning Resources

• Audio EQ Cookbook (Robert Bristow-Johnson): The industry-standard reference sheet containing the exact C equations for calculating Biquad filter coefficients (low-pass, high-pass, peaking, shelving) from sample rate, frequency, and Q.
• EarLevel Engineering (Nigel Redmon): A practical blog series covering wavetable oscillators, linear interpolation, mipmapping against aliasing, ADSR envelope math, and C++ implementations written specifically for embedded and real-time programmers.
• The Audio Programming Book (Boulanger & Lazzarini): A comprehensive guide to writing synthesis engines, envelopes, and filters from scratch in C.
• ARM CMSIS-DSP Library: Built directly into STM32CubeMX (Middleware and Software Packs -> X-CUBE-ALGOBUILD or CMSIS pack). Once you understand the raw C math, arm_biquad_cascade_df1_f32() and arm_sin_f32() use hardware SIMD instructions on your STM32G4 to run filters and math significantly faster.

___

For your first DSP project with that hardware, I would build an 8-key polyphonic wavetable synthesizer with a resonant low-pass filter and an ADSR envelope.
It fits your exact parts list without adding extra hardware complexity, gives you immediate tactile feedback, and covers the three foundational pillars of real-time audio DSP (oscillators, envelopes, and digital filtering). The STM32G474RE is ideal for this because its Cortex-M4F core has a hardware Floating-Point Unit (FPU) and DSP instructions, which handle real-time audio math effortlessly.

Recommended Minimum Viable Scope (MVP)

Keep the system focused on four core firmware blocks:
1. 8-Key Input Scanner (Control Rate)
	• Map the 8 tactile switches to a single musical scale (e.g., C Major or C Minor pentatonic) using internal pull-up resistors (GPIO_PULLUP).
	• Poll and debounce the switches in a low-priority timer interrupt (every ~5–10 ms) rather than inside your audio loop.
2. 4-Voice Polyphonic Oscillator & Mixer (Audio Rate)
	• Precompute a single-cycle wavetable (e.g., a 256- or 512-sample array of a sine, triangle, or sawtooth wave) in flash memory.
	• Run 4 "voice" slots so you can play chords without notes cutting each other off. When a key is pressed, assign it to a free voice and increment its phase accumulator based on the note's frequency.
	• Sum the active voices together and scale them down (e.g., divide by 4) so chords don't clip.
3. ADSR Envelope & Biquad Low-Pass Filter (Audio Rate)
	• Amplitude Envelope: Multiply each voice by a simple Attack-Decay-Sustain-Release (ADSR) curve triggered by key press/release so notes don't click when starting or stopping.
	• Digital Filter: Pass the summed audio through a single 2-pole State Variable Filter (SVF) or Biquad low-pass filter. Even with a hardcoded cutoff frequency at first, writing the difference equation teaches you how sample-by-sample feedback works in DSP.
4. I2S + DMA Audio Output
	• Configure the STM32G4's I2S peripheral (using SPI/I2S in master transmit mode) at a 48 kHz sample rate and 16-bit audio depth to drive the MAX98357A.
	• Use Circular DMA with a ping-pong buffer (Half-Transfer and Transfer-Complete interrupts). While DMA sends one half of the buffer to the MAX98357A, your CPU calculates the next block of samples (e.g., 64 or 128 samples) into the other half.

Hardware & Wiring Guardrails

• Mono vs. Stereo: One MAX98357A drives one 4-ohm speaker. Start with a single mono channel by setting the MAX98357A's SD (Shutdown/Mode) pin appropriately (e.g., selecting Left channel) and sending standard I2S frames. You can add a second module later for stereo panning.
• Power Management: Driving a 4-ohm speaker at 3W pulls noticeable current spikes. Power the MAX98357A from the Nucleo board's 5V pin (sourced from USB) rather than the 3.3V regulator, and place a 100 µF–470 µF electrolytic capacitor across the MAX98357A's VIN and GND pins to prevent brownouts or digital noise from coupling back into the STM32.

Suggested Build Progression

To keep debugging painless, build and verify one stage at a time before adding the next:
1. Stage 1 (Hardware Sanity Check): Output a hardcoded 440 Hz sine wave via I2S + DMA to verify your clock tree, MAX98357A wiring, and speaker audio.
2. Stage 2 (Playable Instrument): Hook up the 8 buttons to trigger 4 polyphonic voices with a basic Attack/Release envelope.
3. Stage 3 (DSP Exploration): Add a second waveform (like a sawtooth) and implement the low-pass filter on the summed output so you can hear harmonics being shaped.
Would you like to dive into:
STM32CubeMX setup (exact clock tree, I2S, and DMA settings for the STM32G474RE)A high-level block diagram showing how the DMA interrupts, voice mixer, and filter connectStarter C code for the wavetable oscillator and ping-pong DMA buffer?

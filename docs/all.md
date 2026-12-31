
System Specification: STM32G474 Polyphonic Synthesizer & Audio Mixer

1. Executive System Overview

This specification establishes the technical requirements, hardware pin allocations, software execution domains, and digital signal processing (DSP) architecture for keyboard-stm—an 8-voice polyphonic synthesizer and digital audio mixer engineered on the STM32G474RE microcontroller (170 MHz ARM Cortex-M4 with FPU).

The system integrates real-time polyphonic waveform generation, dynamic ADSR envelope shaping, active IIR digital filtering, and a multi-channel digital mixer. Audio samples are streamed asynchronously over an I2S3 interface using Direct Memory Access (DMA) double-buffering. User interaction is managed via discrete key switches, multi-bank analog potentiometers, an SPI-driven SSD1306 OLED visualizer, and level-shifted WS2812B telemetry LEDs.

2. Hardware Architecture & Peripheral Pin Mapping

2.1 Microcontroller Resources

* Target MCU: STM32G474RE (64-pin LQFP, 128 KB SRAM, 512 KB Flash)
* Core Frequency: f_{\text{CPU}} = 170\text{ MHz} driven by internal HSI/PLL clock tree
* Audio Interface: I2S3 (configured on SPI3 peripheral with dedicated audio PLL divider)
* Display Interface: SPI2 (Master mode, 10 MHz SCLK)
* LED Interface: TIM1 Channel 1 (PWM + DMA mode) with 74HCT125 level shifter

2.2 Complete Peripheral Pin Allocation Table

Peripheral Function	STM32 Pin	Signal Name	Electrical Configuration	Hardware Destination
I2S3 Audio Output	PC10	I2S3_CK	Alternate Function 6 (Push-Pull)	Class-D Amp BCLK
I2S3 Audio Output	PC12	I2S3_SD	Alternate Function 6 (Push-Pull)	Class-D Amp DIN
I2S3 Audio Output	PA15	I2S3_WS	Alternate Function 6 (Push-Pull)	Class-D Amp LRCLK
I2S3 Audio Output	PC7	I2S3_MCK	Alternate Function 6 (Push-Pull)	Class-D Amp MCLK (Optional)
SPI2 Display	PB13	SPI2_SCK	Alternate Function 5 (Push-Pull)	SSD1306 OLED SCLK
SPI2 Display	PB15	SPI2_MOSI	Alternate Function 5 (Push-Pull)	SSD1306 OLED SDIN
Display Control	PB12	OLED_CS	GPIO Output (Active Low)	SSD1306 OLED CS
Display Control	PB14	OLED_DC	GPIO Output (Data/Cmd)	SSD1306 OLED D/C
Display Control	PB11	OLED_RES	GPIO Output (Active Low)	SSD1306 OLED Reset
Key Inputs (8x)	PC0–PC7	KEY_0..7	GPIO Input (Internal Pull-Up)	Tactile Switches to GND
Analog Controls	PA0–PA3	ADC1_IN1..4	Analog Mode (No Pull)	10k Potentiometers
Bank Switch	PB0	POT_MODE	GPIO Input (Internal Pull-Up)	Mode Toggle Button
WS2812B Telemetry	PA8	TIM1_CH1	Alternate Function 6 (PWM)	74HCT125 Pin 2A (3.3\text{V} \rightarrow 5\text{V})

3. Real-Time Audio Engine & Latency Budget

3.1 Audio Buffer Geometry & Timing

The audio engine operates on a double-buffered (Ping-Pong) DMA architecture. The audio stream uses 16-bit signed PCM stereo format (2 \times 16\text{-bit} halfwords per audio frame).

* Nominal Sample Rate (f_s): 44,100\text{ Hz} (Actual derived rate: f_{s,\text{act}} = 44,271\text{ Hz}, 0.38\% pitch offset compensated in phase accumulator step calculation)
* Buffer Geometry: Double-buffered array containing 2 \times 128 stereo frames (256 halfwords / 512 bytes per half-buffer)
* Half-Buffer Rendering Window (T_{\text{buf}}): T_{\text{buf}} = \frac{128 \text{ frames}}{44,100 \text{ Hz}} = 2.902 \text{ ms}

3.2 Total System Latency Breakdown

To achieve instantaneous tactile responsiveness, the total key-to-sound latency budget is capped at \le 10\text{ ms}.

Latency Phase	Execution Mechanism	Latency Contribution
Key Edge Detection	1 ms Timer Interrupt / High-Priority Scan Task	0.50 \text{ ms} \text{ (Avg)}
DSP Frame Synthesis	Double-Buffer Render Queue (Current Half-Buffer)	2.90 \text{ ms}
DMA Hardware Transfer	I2S Transmit DMA Outflow (Next Half-Buffer)	2.90 \text{ ms}
Total End-to-End Latency	Hardware Input to Acoustic Output	6.30 \text{ ms} \text{ (Worst Case)}

4. Multi-Domain Software Architecture

The software is structured into three priority-tiered execution domains using FreeRTOS to guarantee deterministic audio rendering while maintaining responsive UI telemetry.

┌─────────────────────────────────────────────────────────────────┐
│ REAL-TIME ISR DOMAIN (Highest Priority)                         │
│ - DMA Half-Transfer & Transfer-Complete Interrupts              │
│ - PolyBLEP Oscillator Render & 8-Voice Summation Loop           │
│ - Per-Sample IIR Low-Pass Filter & Output Saturation Guard      │
└─────────────────────────────────────────────────────────────────┘
                                ▲ (Reads active voice states & parameters)
                                │ Atomic Lock-Free Shared Structs
┌───────────────────────────────┴─────────────────────────────────┐
│ CONTROL & VOICE ALLOCATION TASK (Medium Priority - 1 ms Period) │
│ - 1 ms Edge-Triggered Key Switch Scanning                       │
│ - 8-Voice Polyphonic Allocation & Dynamic Voice Stealing        │
│ - Parameter Exponential Smoothing (Anti-Zipper Filtering)       │
└───────────────────────────────┴─────────────────────────────────┘
                                ▲ (Pushes UI telemetry updates)
                                │ FreeRTOS Queue / Lock-Free Ring Buffer
┌───────────────────────────────┴─────────────────────────────────┐
│ UI & VISUALIZATION TASK (Low Priority - 20 Hz Period)           │
│ - SPI2 SSD1306 OLED Rendering (Partial Region Refresh)          │
│ - WS2812B LED Telemetry Updates via TIM1 DMA                    │
└─────────────────────────────────────────────────────────────────┘


5. DSP & Synthesis Engine Specifications

5.1 Band-Limited Oscillator Generation (PolyBLEP)

To eliminate high-frequency aliasing inherent in naive sawtooth and square waveforms, oscillators utilize PolyBLEP (Polynomial Band-Limited Step) residual correction applied to phase accumulators.

The phase accumulator step (\Delta \phi) for a given frequency (f_{\text{note}}) is defined as: \Delta \phi = \frac{f_{\text{note}}}{f_{s,\text{act}}}

For a naive sawtooth wave x(t) = 2\phi - 1, the PolyBLEP residual correction p(\phi) is subtracted at the phase discontinuity (\phi < \Delta \phi and \phi > 1 - \Delta \phi): p(\phi) = \begin{cases} \left(\frac{\phi}{\Delta \phi}\right)^2 - 2\left(\frac{\phi}{\Delta \phi}\right) + 1 & \text{for } 0 \le \phi < \Delta \phi \ -\left(\frac{1 - \phi}{\Delta \phi}\right)^2 + 2\left(\frac{1 - \phi}{\Delta \phi}\right) - 1 & \text{for } 1 - \Delta \phi \le \phi < 1 \ 0 & \text{otherwise} \end{cases}

5.2 Voice Allocation & Stealing Algorithm

* Polyphony Cap: 8 simultaneous active voices mapped to Channels 0..7.
* Trigger Policy: On KEY_DOWN, allocate the first idle channel (VOICE_OFF or RELEASE phase).
* Stealing Policy: If all 8 voices are active when a 9th key is pressed, steal the voice with the lowest instantaneous ADSR envelope amplitude (or the oldest voice in RELEASE).

5.3 Single-Pole IIR Filter & Anti-Zipper Smoothing

To prevent audible "zipper noise" during manual potentiometer sweeps, parameter values (volume gain G and filter cutoff \alpha) are smoothed using a first-order exponential filter: y[n] = \alpha \cdot x[n] + (1 - \alpha) \cdot y[n-1]

Where \alpha \in (0, 1] controls the smoothing time constant, preventing step discontinuities between buffer blocks.

6. Verification & Quantitative Acceptance Criteria

The system implementation must pass the following test criteria before hardware baseline sign-off:

1. CPU Utilization Budget: The DMA buffer rendering interrupt must complete within \le 1.45\text{ ms} (less than 50\% of the 2.902\text{ ms} buffer window at 170\text{ MHz}).
2. Signal Integrity & Distortion: Total Harmonic Distortion plus Noise (THD+N) must measure < 0.1\% at 1\text{ kHz} fundamental sine wave output into a 4\,\Omega load.
3. Buffer Underrun Threshold: Zero DMA buffer underruns permitted during a continuous 60-minute 8-voice polyphonic stress test.
4. Input Responsiveness: Physical key edge to I2S output transition latency measured on a logic analyzer must remain < 7.0\text{ ms}.

**Generated by Claude** (and edited some by me)

**Signal path:** tone/noise generator → 3 biquads → circular DMA → I2S → amp → speaker

## Wiring

| STM32 (I2S2) | Amp |
|---|---|
| PB13 (CK) | BCLK |
| PB12 (WS) | LRC |
| PB15 (SD) | DIN |
| 5V / GND | VIN / GND |

| STM32 (GPIO) | Notes |
|---|---|
| PC0 | C4 |
| PC1 | D4 |
| PC2 | E4 |
| PC3 | F4 |
| PC4 | G4 |
| PC5 | A4 |
| PC6 | B4 |
| PC7 | C5 |

## Milestones
1. **Tone:** play a clean 440 Hz sine. In CubeMX, set I2S2 to master transmit, Philips, 16-bit, 48 kHz, with circular half-word DMA.
2. **RTOS:** have the DMA interrupts wake a high-priority FreeRTOS audio task.
3. **EQ:** add low-shelf, peaking, and high-shelf biquads. Use white noise and a button to toggle bypass.
4. **Measure:** record worst-case cycles with `DWT->CYCCNT`. At 170 MHz, your budget is 170,000 cycles per 1 ms block. Then overload the task on purpose and detect the underrun.
5. **Optimize:** compare your float biquad with a Q31 version, then CMSIS-DSP.
6. **C++:** rewrite the biquad as a small class with no heap use.
7. **Room correction:** add an I2S microphone later, play a sweep, measure the response, and apply cuts.

Build order:

- 440 Hz tone
- One key, then eight
- Sawtooth and EQ
- Measurements: worst-case cycles, underruns, and latency
- Drum samples on a few extra keys
- One piezo pad for velocity, using the same event queue

Stop after step 4 and put it on your resume. By then you'll have a finished, measured project to talk about, and steps 5 and 6 are extras. Don't let them delay your C, RTOS, and interview practice.

Your next task is still the 440 Hz tone. Get that playing before you wire any switches.

**Learn one concept at a time by hearing it on your keyboard.** For each one, predict what will happen, build it, measure it, then explain it aloud in a minute.

| # | Build | What you learn |
|---|---|---|
| 1 | Sawtooth voice | Harmonics, sampling, Nyquist, aliasing |
| 2 | Wavetable sine | Interpolation, trading memory for CPU |
| 3 | One low-pass biquad | IIR filters, cutoff, Q, stability |
| 4 | 3-band EQ | Shelf and peaking filters, cascading, headroom |
| 5 | Q31 biquad | Fixed-point, saturation, rounding |
| 6 | FIR filter and FFT | Convolution, phase, windowing, latency |
| 7 | Room correction with an I2S mic | Impulse response, target curves, why you don't boost nulls |

**Steps 1–5 are the priority for the audio role.** For 6 and 7, being able to explain the ideas is a good start.

## Start with the sawtooth
Replace `sinf(p->phase)` with:

```c
(p->phase / 3.14159265f - 1.0f)
```

It will sound much brighter. Then temporarily set one key to about **3000 Hz** and sweep it slowly upward. You'll hear faint tones moving *down* as the pitch goes up. That's aliasing: harmonics above 24 kHz folding back into the range you can hear.

## Use Python alongside it
Before writing each filter in C, plot its frequency response with NumPy and SciPy, then check that the board matches. It makes the math visible, and Boston Engineering asks for Python too.

## What to read
- **The Scientist and Engineer's Guide to DSP** by Steven W. Smith: free online and light on math. Start with sampling, convolution, and the introduction to digital filters.
- **Audio EQ Cookbook** by Robert Bristow-Johnson: the standard biquad formulas you'll use in steps 3 and 4.
- **CMSIS-DSP documentation:** compare your filters with ARM's optimized versions.

Read only what the current step needs. It's easy to spend weeks on theory and have nothing to demo.

**You're ready to move on from step 1 when you can answer:** if you play a 5 kHz sawtooth at a 48 kHz sample rate, which harmonic is the first to alias, and what frequency do you hear it at?

**That explains it.** The byte-wide peripheral setting was corrupting the sample size, which is why 300 and 3000 turned harsh. Before wiring keys, confirm 300 is now clean and much quieter.

## audio.c
`audio.h` and `main.c` don't change.

```c
#include "audio.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <math.h>

extern I2S_HandleTypeDef hi2s2;

#define FRAMES 48
#define KEYS   8
#define AMP    500.0f                   // keep at or below 4000 for 8 voices
#define TWO_PI 6.2831853f

typedef struct { uint8_t key, on; } KeyEvent;
typedef struct { float phase, step, env, target; } Voice;

static const float freq[KEYS] = {261.63f, 293.66f, 329.63f, 349.23f,
                                 392.00f, 440.00f, 493.88f, 523.25f};
static Voice voice[KEYS];
static int16_t buf[FRAMES * 2 * 2];
static int16_t *volatile ready;
static TaskHandle_t audioTask;
static QueueHandle_t keys;
static volatile uint32_t underruns, worst;

static void wake(int16_t *half) {
    BaseType_t woken = pdFALSE;
    ready = half;
    vTaskNotifyGiveFromISR(audioTask, &woken);
    portYIELD_FROM_ISR(woken);
}
void HAL_I2S_TxHalfCpltCallback(I2S_HandleTypeDef *h) { wake(buf); }
void HAL_I2S_TxCpltCallback(I2S_HandleTypeDef *h)     { wake(buf + FRAMES * 2); }

static void KeyTask(void *arg) {
    uint8_t state = 0, lock[KEYS] = {0};
    TickType_t t = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&t, pdMS_TO_TICKS(1));
        uint8_t now = (uint8_t)~GPIOC->IDR;         // pressed = 1
        for (uint8_t k = 0; k < KEYS; k++) {
            if (lock[k]) { lock[k]--; continue; }
            uint8_t bit = 1u << k;
            if ((now ^ state) & bit) {
                state ^= bit;
                lock[k] = 10;                       // ignore bounce for 10 ms
                KeyEvent e = { k, (now & bit) != 0 };
                xQueueSend(keys, &e, 0);
            }
        }
    }
}

static void AudioTask(void *arg) {
    for (int v = 0; v < KEYS; v++) voice[v].step = TWO_PI * freq[v] / 48000.0f;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    if (HAL_I2S_Transmit_DMA(&hi2s2, (uint16_t *)buf, FRAMES * 2 * 2) != HAL_OK)
        Error_Handler();
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 1) underruns++;
        uint32_t start = DWT->CYCCNT;

        KeyEvent e;
        while (xQueueReceive(keys, &e, 0) == pdTRUE)
            voice[e.key].target = e.on ? 1.0f : 0.0f;

        int16_t *out = ready;
        for (int i = 0; i < FRAMES; i++) {
            float mix = 0.0f;
            for (int v = 0; v < KEYS; v++) {
                Voice *p = &voice[v];
                p->env += 0.002f * (p->target - p->env);   // ~10 ms fade
                mix += p->env * sinf(p->phase);
                p->phase += p->step;
                if (p->phase > TWO_PI) p->phase -= TWO_PI;
            }
            out[2 * i] = out[2 * i + 1] = (int16_t)lrintf(AMP * mix);
        }

        uint32_t used = DWT->CYCCNT - start;
        if (used > worst) worst = used;
    }
}

void Audio_Start(void) {
    keys = xQueueCreate(16, sizeof(KeyEvent));
    if (keys == NULL ||
        xTaskCreate(AudioTask, "audio", 512, NULL, configMAX_PRIORITIES - 1, &audioTask) != pdPASS ||
        xTaskCreate(KeyTask, "keys", 256, NULL, configMAX_PRIORITIES - 2, NULL) != pdPASS)
        Error_Handler();
}
```

I haven't run this on hardware.

## Bring it up
1. **Wire one key first.** It should be silent until pressed, then fade in and out without clicks.
2. Add the other seven and try a chord: C, E, and G.
3. Check `worst`. All eight voices are calculated even when silent, so expect up to about 130,000 of your 170,000 cycles. If it's higher, build with `-O2`.

**If a note plays constantly,** that pin is reading low: check for a switch turned 90° or a missing pull-up.

Send me `worst` once it plays. That number is your "before" for the wavetable optimization.

**Generated by Gemini**

Moving from a working proof-of-concept (getting basic notes to sound) to a professional embedded audio project is all about establishing clean boundaries and specifications *before* writing more code. In commercial product development, this prevents "spaghetti state," race conditions between interrupts and RTOS tasks, and unexpected audio glitches.

Here is a step-by-step roadmap for how to design and structure your **`keyboard-stm`** project using professional systems engineering practices:

---

### Step 1: Write a System Specification & Constraints Document
Before drawing architecture diagrams, define your project's technical boundaries:

* **Audio Performance Targets**:
  * **Sample Rate & Bit Depth**: e.g., 44.1kHz, 16-bit signed PCM, stereo or mono.
  * **Latency Budget**: Target total buffer latency e.g., a 128-sample buffer at (44.1kHz gives ~2.9ms per buffer; aiming for <10ms total key-to-sound latency is professional standard).
  * **Polyphony**: Fixed limit of 8 simultaneous voices.
* **Hardware & Resource Limits**:
  * Microcontroller targets (STM32G474 clock speed, RAM/Flash allocation).
  * Output Interface (I2S DAC vs. internal DAC/PWM).
  * Input Specs (8 GPIO keys, debouncing requirements, volume/cutoff potentiometers).

---

### Step 2: Define the Software Architecture & Execution Domains
Separate your system clearly into **three execution priorities** to guarantee that audio never stutters regardless of what the user interface is doing:

```
┌─────────────────────────────────────────────────────────────────┐
│ HIGH PRIORITY: Hardware Audio Interrupt (I2S / DMA Half/Full)   │
│ - Fills Ping-Pong buffer slots on strict microsecond deadlines   │
│ - Renders oscillators, ADSR envelopes, and 8-channel mixer      │
└─────────────────────────────────────────────────────────────────┘
                                ▲ (Reads voice & parameter state)
                                │ Thread-safe lock-free queues/flags
┌───────────────────────────────┴─────────────────────────────────┐
│ MEDIUM PRIORITY: FreeRTOS Voice & DSP Control Task             │
│ - Voice allocation (maps pressed keys to active voices)        │
│ - Calculates filter coefficients and envelope target gains      │
└─────────────────────────────────────────────────────────────────┘
                                ▲ (Receives raw UI events)
                                │ FreeRTOS Queue
┌───────────────────────────────┴─────────────────────────────────┐
│ LOW PRIORITY: FreeRTOS UI & Hardware Input Scanning Task        │
│ - Scans GPIO key matrix with software debouncing                │
│ - Reads ADC values for potentiometers (cutoff, volume, ADSR)    │
└─────────────────────────────────────────────────────────────────┘
```

---

### Step 3: Design Data Structures & Header Interfaces ("The Contracts")
Define your C headers and data structures before writing the implementation files. This creates clean API contracts between modules:

1. **`audio_buffer.h`**: Defines ping-pong buffer sizes, sample types (`int16_t` vs. `float`), and DMA callbacks.
2. **`voice.h`**: Defines a single synth voice structure:
   * Current phase & phase increment (Delta phase)
   * Oscillator waveform type (sine, saw, square)
   * ADSR state machine (Attack, Decay, Sustain, Release parameters & current gain)
3. **`mixer.h`**: Defines master volume scaling, headroom calculation, and buffer rendering routines.
4. **`filter.h`**: Defines the IIR low-pass filter state variables and coefficient update functions.
5. **`events.h`**: Defines thread-safe event structs (e.g., `NOTE_ON`, `NOTE_OFF`, `PARAM_CHANGE`).

---

### Step 4: Establish a Milestone-Driven Build Plan
Instead of implementing everything at once, build and verify each layer incrementally:

* **Milestone 1: The Glitch-Free Silence/Tone Engine**
  * Set up I2S + DMA ping-pong buffers.
  * Verify with a toggle pin on an oscilloscope or logic analyzer inside the DMA interrupt to measure **CPU load** (time spent in ISR vs. idle time).
* **Milestone 2: Monophonic Voice Engine**
  * Implement a single phase accumulator and ADSR envelope generator.
  * Test envelope transitions (`ATTACK` -> `DECAY` -> `SUSTAIN` -> `RELEASE`).
* **Milestone 3: 8-Voice Polyphonic Mixer**
  * Instantiate an array of 8 voices.
  * Implement the summation and headroom scaling in the buffer fill loop.
* **Milestone 4: FreeRTOS Control Integration**
  * Move key debouncing and voice allocation into a dedicated FreeRTOS task.
  * Pass events to the audio rendering engine using lock-free atomic flags or queues.
* **Milestone 5: Filtering & Parametric Controls**
  * Add the IIR low-pass filter step to the mixed audio stream.
  * Map potentiometers/encoders to filter cutoff and envelope rates.

---

### Step 5: Define Your Verification & Benchmarking Metrics
Professional projects have objective test criteria:

* **CPU Utilization Budget**: Measure the microsecond execution time of your DMA buffer rendering loop. Your DSP rendering should consume less than 50% of the total available buffer time to leave headroom for other tasks.
* **Jitter & Underrun Detection**: Add an underrun counter that increments whenever a DMA buffer callback fires before the software has finished rendering the next audio frame.
* **Worst-Case Polyphony Stress Test**: Test playing all 8 keys simultaneously with max envelope decay while sweeping a filter to ensure audio does not crackle or clip.

---

🎹 A great place to begin is drafting **Step 1** (your spec sheet) and **Step 3** (defining your `Voice_t` struct and buffer layouts in C headers).

**Generated by Gemini**

DSP application design relies on architecture diagrams to map data movement and analytical plots to verify math and frequency behavior.

### Architecture & Structural Diagrams

These charts show how samples move from input to output and how algorithms are wired together in code or hardware:

- **Signal Flow Graphs (SFGs).** Used at the low-level algorithm stage (like designing an IIR biquad filter or comb filter). They use nodes for summing points and directed arrows labeled with gains or unit delays (z⁻¹) to map difference equations directly to code. [1] (https://en.wikipedia.org/wiki/Signal-flow_graph), [2] (https://www.youtube.com/watch?v=PNtMyWo8Pj8), [3] (https://www.dsprelated.com/freebooks/filters/Signal_Flow_Graph.html), [4] (https://www.youtube.com/watch?v=9jJxCwesNNM&t=327)

- **System Block Diagrams.** Used for high-level architecture. Blocks represent major processing stages (e.g., ADC → Anti-aliasing Filter → FFT → Compressor → DAC), and arrows show data paths, sample rates, and buffer sizes. [1] (https://staff.fnwi.uva.nl/r.vandenboomgaard/SignalProcessing/Applications/ControlTheory/sdomain_block_diagrams.html), [2] (https://www.youtube.com/watch?v=Opw4N9PsMyo), [3] (https://www.edn.com/graphical-programming-for-dsps/)

- **Timing & Concurrency Diagrams.** Critical for real-time embedded DSP. These map DMA (Direct Memory Access) ping-pong buffer swaps, interrupt service routines (ISRs), and RTOS task priorities to verify that audio/sensor blocks finish processing before the next hardware deadline.

- **State Machines.** Used when the DSP pipeline changes behavior dynamically based on thresholds or user input—such as attack/decay/release envelopes in a dynamic compressor, voice activity detection (VAD), or UI mode switching.

### Analytical & Verification Plots

During prototyping (in tools like Python, MATLAB, or C++ test harnesses), engineers plot the math to ensure stability and sound/signal quality before deploying to a microcontroller: [1] (https://www.researchgate.net/figure/Flowchart-of-DSP-software-development-process_fig7_3051058)

- Frequency Response (Bode Plots). Plots magnitude (dB) and phase shift across frequency. Essential for verifying filter cutoff slopes, EQ curves, and phase distortion.

- **Pole-Zero Plots.** Maps the roots of a filter's transfer function on the complex z-plane. Used to check filter stability (poles must stay inside the unit circle) and visualize resonant frequencies.

- **Time-Domain & Impulse Response Plots.** Shows raw sample values over time to inspect step responses, ringing, clipping, or latency.

- **Spectrograms (Waterfall Plots).** Displays frequency content, amplitude, and time simultaneously using color intensity—useful for spotting aliasing, harmonics, or noise floors in real-time signals.

___

### Quick Summary by Design Phase

**System Architecture**

Primary Charts Used
- Block Diagrams
- Timing Diagrams

**Main Goal:** Plan memory buffers, sample rates, and hardware deadlines
___

**Algorithm Math**

Primary Charts Used
- Signal Flow Graphs
- Pole-Zero Plots
**Main Goal:** Translate equations into delay lines and check filter stability

___

**Tuning & Testing**

Primary Charts Used
- Bode Plots
- Spectrograms
- Waveforms	
**Main Goal:** Verify frequency response, check for aliasing, and inspect output

**Generated by Gemini**

For an embedded musical instrument and mixing project like your **`keyboard-stm`** (built on an STM32 micro-controller with C and FreeRTOS), the software architecture is typically divided into two distinct execution domains: a **deterministic real-time audio pipeline** (driven by hardware interrupts) and a **control/event domain** (driven by an RTOS task scheduler).

---

### **High-Level Architectural Domains**

```
┌───────────────────────────────────────────────────────────┐
│              Control & Event Domain (RTOS Tasks)           │
│  - Key Matrix Scanning & Debouncing                       │
│  - Parameter Controls (Potentiometers / Rotaries)         │
│  - Voice Allocation & ADSR Triggering                     │
└─────────────────────────────┬─────────────────────────────┘
                              │ Event Queues / Shared Memory
┌─────────────────────────────▼─────────────────────────────┐
│          Real-Time DSP & Output Domain (DMA / ISR)        │
│  - Oscillators (Phase Accumulators & LUTs)                │
│  - ADSR Envelope Scaling                                  │
│  - Polyphonic 8-Channel Mixer                             │
│  - IIR Low-Pass Filter                                    │
│  - DMA Double-Buffering to I2S DAC                        │
└───────────────────────────────────────────────────────────┘
```

---

### **Major Software Components**

#### **1. Hardware Driver & Peripheral Layer**
* **GPIO Key Scanner**: Reads the physical input pins for the 8 keys and applies debouncing logic to detect `Key_Down` and `Key_Up` events.
* **I2S / DAC Driver**: Configures the STM32's I2S or DAC peripheral to output audio samples continuously at a fixed sampling rate (e.g., 44.1 kHz).
* **DMA Double-Buffering (Ping-Pong Engine)**: Configures Direct Memory Access (DMA) to stream half of a double-buffer (Buffer A) to the DAC hardware while your DSP code populates the other half (Buffer B) in memory.

#### **2. DSP & Synthesis Engine (Audio Processing)**
* **Phase Accumulator / Oscillators**: Generates waveform samples for each active note using phase increments calculated from target pitch frequencies, reading from a sine lookup table (LUT) or computing mathematical ramps (saw, square, triangle).
* **ADSR Envelope Generators**: State machines that scale the volume amplitude of each active key over time through Attack, Decay, Sustain, and Release phases so notes start and fade smoothly.
* **Polyphonic 8-Channel Mixer Engine**: Takes the current sample value from each of the 8 active voices, sums them together into a master channel, and applies headroom scaling or soft clipping to prevent digital overflow distortion.
* **Digital Filtering (Tone Shaping)**: Passes the mixed sample through a single-pole IIR low-pass filter (exponential moving average) to remove unwanted high-frequency harshness and shape the overall timbre.

#### **3. Application & RTOS Control Layer**
* **FreeRTOS Task Scheduler**: Decouples UI button scanning and parameter adjustments from the audio generation thread. 
* **Voice Allocator**: Translates active key presses into voice assignments, mapping physical keys to oscillator frequencies and triggering envelope state changes.

---

### **How Data Flows Through the System**

1. **User presses Key 3**: The GPIO scanning task detects the pin state change and pushes a `Key_Down(Frequency)` event to the voice allocator.
2. **Voice Allocator Updates State**: Assigns Voice Channel 3 a target phase step ( \\(\Delta\text{phase}\\) ) and transitions Voice 3's ADSR state machine to `ATTACK`.
3. **DMA Interrupt Fires (Buffer Half-Complete)**: The I2S DAC finishes playing Buffer A. The DMA interrupt triggers the CPU to render the next frame into Buffer B.
4. **DSP Loop Computes Audio Frame**:
   * For each sample index in Buffer B:
     1. Advance phase accumulators for active voices.
     2. Multiply raw waveforms by current ADSR envelope gain values.
     3. Sum all 8 voice samples together in the mixer.
     4. Pass the master sample through the IIR low-pass filter.
     5. Store the final 16-bit integer sample in Buffer B.
5. **Continuous Loop**: Buffer B is handed back to DMA, and the cycle repeats without audio stutters or drops.

---

🎛️ We could write out a simple C struct layout for your voice channels and ping-pong buffers to start building the `keyboard-stm` source structure.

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

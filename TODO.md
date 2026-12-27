Build a **real-time 3-band EQ** on the STM32G474. The board generates its own test signals, so you don't need an audio input to start. You need the G474, one I2S amp, and a 4–8 Ω speaker.

**Signal path:** tone/noise generator → 3 biquads → circular DMA → I2S → amp → speaker

## Wiring
This assumes a Nucleo-G474RE and a MAX98357A-type amp, so check your boards' labels.

| STM32 (I2S2) | Amp |
|---|---|
| PB13 (CK) | BCLK |
| PB12 (WS) | LRC |
| PB15 (SD) | DIN |
| 5V / GND | VIN / GND |

**Never ground either speaker output or connect one to a line input.** Both sides are driven on this type of amp. Start at low volume.

## Milestones
1. **Tone:** play a clean 440 Hz sine. In CubeMX, set I2S2 to master transmit, Philips, 16-bit, 48 kHz, with circular half-word DMA.
2. **RTOS:** have the DMA interrupts wake a high-priority FreeRTOS audio task.
3. **EQ:** add low-shelf, peaking, and high-shelf biquads. Use white noise and a button to toggle bypass.
4. **Measure:** record worst-case cycles with `DWT->CYCCNT`. At 170 MHz, your budget is 170,000 cycles per 1 ms block. Then overload the task on purpose and detect the underrun.
5. **Optimize:** compare your float biquad with a Q31 version, then CMSIS-DSP.
6. **C++:** rewrite the biquad as a small class with no heap use.
7. **Room correction:** add an I2S microphone later, play a sweep, measure the response, and apply cuts.

**Milestones 1–4 are your interview-ready version.**

## Core of milestones 1 and 2

```c
#define FRAMES 48                       // 1 ms at 48 kHz
static int16_t buf[FRAMES * 2 * 2];     // stereo, two halves
static int16_t *volatile ready;
static TaskHandle_t audioTask;          // set by xTaskCreate
static volatile uint32_t underruns;

static void wake(int16_t *half) {
    BaseType_t woken = pdFALSE;
    ready = half;
    vTaskNotifyGiveFromISR(audioTask, &woken);
    portYIELD_FROM_ISR(woken);
}
void HAL_I2S_TxHalfCpltCallback(I2S_HandleTypeDef *h) { wake(buf); }
void HAL_I2S_TxCpltCallback(I2S_HandleTypeDef *h)     { wake(buf + FRAMES * 2); }

void AudioTask(void *arg) {
    const float step = 2.0f * 3.14159265f * 440.0f / 48000.0f;
    float phase = 0.0f;
    HAL_I2S_Transmit_DMA(&hi2s2, (uint16_t *)buf, FRAMES * 2 * 2);
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 1) underruns++;
        int16_t *out = ready;
        for (int i = 0; i < FRAMES; i++) {
            int16_t s = (int16_t)(3000.0f * sinf(phase));
            out[2 * i] = out[2 * i + 1] = s;
            phase += step;
            if (phase > 6.2831853f) phase -= 6.2831853f;
        }
    }
}
```

I haven't run this on hardware. Two likely snags:
- **DMA interrupt priority:** it must be numerically equal to or greater than `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY`.
- **Sample rate:** it may not be exactly 48 kHz. Measure WS with your logic analyzer and work out why, because clocking is a good interview topic.

## Start now
Get milestone 1 playing, then capture BCLK, WS, and SD on the logic analyzer. Before moving on, answer this without notes: **why does the DMA buffer have two halves, and what do you hear if you miss the deadline?**

Send me your answer and the capture, and I'll review them as your interviewer. Which amp module and speaker do you have?

That's everything you need: **the MAX98357A works well here, and a 4 Ω speaker is within its spec.** It needs no MCLK and accepts 3.3 V logic while running from 5 V, so the wiring and code above still apply.

## Amp setup
- **GAIN:** leave it unconnected for 9 dB.
- **SD:** this is shutdown/channel select, *not* serial data. Most breakouts pull it up to play a mono mix of left and right. If yours is silent, check this pin first.
- **DIN:** this is where the STM32's I2S data pin (PB15) goes.
- **Speaker:** use one rated for 3 W or more if you have it. The amp can deliver about 3 W into 4 Ω at 5 V. The code's 3000 amplitude is only about 9% of full scale, or tens of milliwatts, so start there.
- **Power:** the Nucleo's 5 V pin is fine at this volume. Use your bench supply at 5 V with a shared ground before turning it up.

## First session
1. In CubeMX, set the system clock to 170 MHz and enable I2S2 TX with circular DMA. Turn MCLK output off.
2. Enable FreeRTOS and move the HAL timebase from SysTick to a spare timer, such as TIM6.
3. Before connecting the speaker, capture BCLK, WS, and DIN at 24 MS/s if your analyzer supports it.
4. Check the capture:

| Signal | Expect |
|---|---|
| WS | About 48 kHz |
| BCLK | 32 × WS, about 1.536 MHz |
| DIN | Changing data, MSB one BCLK after each WS edge |

5. Power down, connect the speaker, and play the tone.

**If it doesn't work:**
- **No clocks:** DMA or I2S never started.
- **Good clocks, no sound:** check SD, DIN, and power.
- **Buzzing or a rough tone:** check for missed deadlines or the wrong data width.

## Predict before you measure
With a 170 MHz I2S clock and 16-bit stereo frames, the hardware can only divide by whole numbers:

`WS = 170 MHz / (32 × N)`

**Which N gets closest to 48 kHz, what sample rate does it give, and what is the percentage error?** Then tell me what happens over time if a source running at exactly 48 kHz feeds this output.

Send me your answers with the capture. That second question leads into clock drift, a real problem in audio products.

...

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
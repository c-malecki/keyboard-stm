**Signal path:** tone/noise generator → 3 biquads → circular DMA → I2S → amp → speaker

## Wiring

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

## Wiring
| Key | C4 | D4 | E4 | F4 | G4 | A4 | B4 | C5 |
|---|---|---|---|---|---|---|---|---|
| Pin | PC0 | PC1 | PC2 | PC3 | PC4 | PC5 | PC6 | PC7 |

- Connect one side of each switch to its pin and the other to GND. On 4-leg switches, use **diagonal legs**, since some of the legs are already joined.
- In CubeMX, set PC0–PC7 to **GPIO_Input** with **Pull-up**, then regenerate.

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
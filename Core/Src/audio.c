#include "audio.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <math.h>

extern I2S_HandleTypeDef hi2s2;

#define FRAMES 48
#define KEYS 8
#define AMP 3000.0f // keep at or below 4000 for 8 voices
#define TWO_PI 6.2831853f

typedef struct
{
    uint8_t key, on;
} KeyEvent;

typedef struct
{
    float phase, step, env, target;
} Voice;

static const float freq[KEYS] = { 261.63f, 293.66f, 329.63f, 349.23f,
                                  392.00f, 440.00f, 493.88f, 523.25f };
static Voice voice[KEYS];
static int16_t buf[FRAMES * 2 * 2];
static int16_t *volatile ready;
static TaskHandle_t audioTask;
static QueueHandle_t keys;
static volatile uint32_t underruns, worst;

static void wake(int16_t *half)
{
    BaseType_t woken = pdFALSE;
    ready = half;
    vTaskNotifyGiveFromISR(audioTask, &woken);
    portYIELD_FROM_ISR(woken);
}

void HAL_I2S_TxHalfCpltCallback(I2S_HandleTypeDef *h)
{
    wake(buf);
}

void HAL_I2S_TxCpltCallback(I2S_HandleTypeDef *h)
{
    wake(buf + FRAMES * 2);
}

static void KeyTask(void *arg)
{
    uint8_t state = 0, lock[KEYS] = { 0 };
    TickType_t t = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&t, pdMS_TO_TICKS(1));
        uint8_t now = (uint8_t)~GPIOC->IDR; // pressed = 1
        for (uint8_t k = 0; k < KEYS; k++) {
            if (lock[k]) {
                lock[k]--;
                continue;
            }
            uint8_t bit = 1u << k;
            if ((now ^ state) & bit) {
                state ^= bit;
                lock[k] = 10; // ignore bounce for 10 ms
                KeyEvent e = { k, (now & bit) != 0 };
                xQueueSend(keys, &e, 0);
            }
        }
    }
}

static void AudioTask(void *arg)
{
    for (int v = 0; v < KEYS; v++)
        voice[v].step = TWO_PI * freq[v] / 48000.0f;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    if (HAL_I2S_Transmit_DMA(&hi2s2, (uint16_t *)buf, FRAMES * 2 * 2) != HAL_OK)
        Error_Handler();
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 1)
            underruns++;
        uint32_t start = DWT->CYCCNT;

        KeyEvent e;
        while (xQueueReceive(keys, &e, 0) == pdTRUE)
            voice[e.key].target = e.on ? 1.0f : 0.0f;

        int16_t *out = ready;
        for (int i = 0; i < FRAMES; i++) {
            float mix = 0.0f;
            for (int v = 0; v < KEYS; v++) {
                Voice *p = &voice[v];
                p->env += 0.002f * (p->target - p->env); // ~10 ms fade
                mix += p->env * sinf(p->phase);
                p->phase += p->step;
                if (p->phase > TWO_PI)
                    p->phase -= TWO_PI;
            }
            out[2 * i] = out[2 * i + 1] = (int16_t)lrintf(AMP * mix);
        }

        uint32_t used = DWT->CYCCNT - start;
        if (used > worst)
            worst = used;
    }
}

void Audio_Start(void)
{
    keys = xQueueCreate(16, sizeof(KeyEvent));
    if (keys == NULL
        || xTaskCreate(AudioTask, "audio", 512, NULL, configMAX_PRIORITIES - 1, &audioTask)
            != pdPASS
        || xTaskCreate(KeyTask, "keys", 256, NULL, configMAX_PRIORITIES - 2, NULL) != pdPASS)
        Error_Handler();
}
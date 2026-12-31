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

/**
 ******************************************************************************
 * @file    delay.h
 * @brief   STM32H7 reusable delay and timing utilities.
 *
 * @note
 *   - Microsecond delays use the Cortex-M DWT cycle counter.
 *   - Millisecond delays can use HAL_Delay() or a DWT busy wait.
 *   - Call Delay_Init() after SystemClock_Config().
 *   - Call Delay_RefreshClock() after changing the CPU clock at runtime.
 ******************************************************************************
 */

#ifndef DELAY_H
#define DELAY_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Non-blocking millisecond timer.
 *
 * Unsigned subtraction is used internally, so HAL_GetTick() wraparound is
 * handled correctly.
 */
typedef struct
{
    uint32_t start_ms;
    uint32_t period_ms;
} DelayTimerMs;

/**
 * @brief Enable and verify the Cortex-M DWT cycle counter.
 *
 * This function also refreshes SystemCoreClock and stores the current
 * core-clock frequency for time conversion.
 *
 * @return true when the cycle counter is running; otherwise false.
 *
 * @note Call this after HAL_Init() and SystemClock_Config().
 */
bool Delay_Init(void);

/**
 * @brief Refresh the stored CPU/core clock frequency.
 *
 * Call this after changing the system clock at runtime.
 */
void Delay_RefreshClock(void);

/**
 * @brief Check whether Delay_Init() completed successfully.
 *
 * @return true if DWT timing is available.
 */
bool Delay_IsInitialized(void);

/**
 * @brief Return the currently stored core clock frequency.
 *
 * @return Core clock frequency in hertz.
 */
uint32_t Delay_GetCoreClockHz(void);

/**
 * @brief Blocking microsecond delay using DWT->CYCCNT.
 *
 * @param microseconds Delay duration in microseconds.
 *
 * @note
 *   The requested delay is a minimum delay. Interrupt execution can make the
 *   actual delay longer, but not shorter.
 */
void Delay_us(uint32_t microseconds);

/**
 * @brief Standard blocking millisecond delay using HAL_Delay().
 *
 * @param milliseconds Delay duration in milliseconds.
 *
 * @note
 *   HAL_Delay() depends on the HAL time base. Under an RTOS, use the RTOS delay
 *   API for ordinary task delays when appropriate.
 */
void Delay_ms(uint32_t milliseconds);

/**
 * @brief Blocking millisecond delay using DWT instead of the HAL tick.
 *
 * @param milliseconds Delay duration in milliseconds.
 *
 * @warning This function occupies the CPU for the entire delay.
 */
void Delay_msBusy(uint32_t milliseconds);

/**
 * @brief Busy-wait for a specified number of core clock cycles.
 *
 * @param cycles Number of CPU cycles to wait.
 */
void Delay_Cycles(uint32_t cycles);

/**
 * @brief Read the current 32-bit DWT cycle counter.
 *
 * @return Current DWT->CYCCNT value.
 */
uint32_t Delay_GetCycles(void);

/**
 * @brief Calculate elapsed cycles since a previous cycle-counter value.
 *
 * @param start_cycles Value previously returned by Delay_GetCycles().
 * @return Elapsed core cycles, with one 32-bit wrap handled naturally.
 */
uint32_t Delay_ElapsedCycles(uint32_t start_cycles);

/**
 * @brief Convert a cycle count to microseconds.
 *
 * @param cycles Number of core cycles.
 * @return Truncated duration in microseconds.
 */
uint32_t Delay_CyclesToUs(uint32_t cycles);

/**
 * @brief Calculate elapsed microseconds since a previous cycle-counter value.
 *
 * @param start_cycles Value previously returned by Delay_GetCycles().
 * @return Truncated elapsed time in microseconds.
 *
 * @note The interval must be shorter than one complete 32-bit CYCCNT wrap.
 *       At 400 MHz, one wrap is approximately 10.7 seconds.
 */
uint32_t Delay_ElapsedUs(uint32_t start_cycles);

/**
 * @brief Return the HAL millisecond tick.
 *
 * @return HAL_GetTick() value.
 */
uint32_t Delay_GetTickMs(void);

/**
 * @brief Test whether a millisecond timeout has expired.
 *
 * @param start_ms   Start tick from Delay_GetTickMs() or HAL_GetTick().
 * @param timeout_ms Timeout duration in milliseconds.
 * @return true when timeout_ms has elapsed.
 *
 * @note Correct across HAL_GetTick() wraparound.
 */
bool Delay_HasElapsedMs(uint32_t start_ms, uint32_t timeout_ms);

/**
 * @brief Start or restart a non-blocking millisecond timer.
 *
 * @param timer     Timer object.
 * @param period_ms Timer period in milliseconds.
 */
void DelayTimer_Start(DelayTimerMs *timer, uint32_t period_ms);

/**
 * @brief Check whether a non-blocking timer has expired.
 *
 * @param timer Timer object.
 * @return true if the configured period has elapsed.
 */
bool DelayTimer_Expired(const DelayTimerMs *timer);

/**
 * @brief Restart a timer using its existing period.
 *
 * @param timer Timer object.
 */
void DelayTimer_Restart(DelayTimerMs *timer);

/**
 * @brief Check expiration and restart immediately when expired.
 *
 * @param timer Timer object.
 * @return true once for each detected expiration.
 *
 * @note Restart is based on the current tick. This avoids repeated immediate
 *       expirations after a long blocking operation.
 */
bool DelayTimer_ExpiredAndRestart(DelayTimerMs *timer);

#ifdef __cplusplus
}
#endif

#endif /* DELAY_H */

/**
 ******************************************************************************
 * @file    delay.c
 * @brief   STM32H7 reusable delay and timing utilities.
 ******************************************************************************
 */

#include "delay.h"
#include "main.h"

#include <limits.h>
#include <stddef.h>

#define DELAY_US_PER_SECOND          (1000000ULL)
#define DELAY_MS_PER_SECOND          (1000ULL)
#define DELAY_DWT_UNLOCK_KEY         (0xC5ACCE55UL)
#define DELAY_DWT_LAR_ADDRESS        (0xE0001FB0UL)

/*
 * Limit each wait to less than half of the 32-bit counter range.
 * This keeps the unsigned elapsed-time comparison simple and robust.
 */
#define DELAY_MAX_CYCLE_CHUNK        (0x7FFFFFFFUL)

static uint32_t delay_core_clock_hz = 0U;
static bool delay_initialized = false;

static void Delay_DwtUnlock(void);
static bool Delay_EnsureInitialized(void);
static void Delay_WaitCycleChunk(uint32_t cycles);
static void Delay_WaitTotalCycles(uint64_t total_cycles);
static uint64_t Delay_TimeToCycles(uint32_t value, uint32_t units_per_second);

bool Delay_Init(void)
{
    uint32_t start_cycles;

    SystemCoreClockUpdate();
    delay_core_clock_hz = SystemCoreClock;

    if (delay_core_clock_hz == 0U)
    {
        delay_initialized = false;
        return false;
    }

    /* Enable trace/debug blocks, including DWT. */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;

    /*
     * Cortex-M7 implementations use a lock access register for DWT.
     * A direct address is used so this remains compatible with CMSIS versions
     * that do not expose LAR as a DWT_Type structure member.
     */
    Delay_DwtUnlock();

    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    __DSB();
    __ISB();

    /* Verify that the counter actually advances. */
    start_cycles = DWT->CYCCNT;

    for (volatile uint32_t i = 0U; i < 32U; ++i)
    {
        __NOP();
    }

    delay_initialized = (DWT->CYCCNT != start_cycles);
    return delay_initialized;
}

void Delay_RefreshClock(void)
{
    SystemCoreClockUpdate();
    delay_core_clock_hz = SystemCoreClock;
}

bool Delay_IsInitialized(void)
{
    return delay_initialized;
}

uint32_t Delay_GetCoreClockHz(void)
{
    return delay_core_clock_hz;
}

void Delay_us(uint32_t microseconds)
{
    uint64_t total_cycles;

    if (microseconds == 0U)
    {
        return;
    }

    if (!Delay_EnsureInitialized())
    {
        return;
    }

    total_cycles = Delay_TimeToCycles(microseconds,
                                     (uint32_t)DELAY_US_PER_SECOND);
    Delay_WaitTotalCycles(total_cycles);
}

void Delay_ms(uint32_t milliseconds)
{
    HAL_Delay(milliseconds);
}

void Delay_msBusy(uint32_t milliseconds)
{
    uint64_t total_cycles;

    if (milliseconds == 0U)
    {
        return;
    }

    if (!Delay_EnsureInitialized())
    {
        return;
    }

    total_cycles = Delay_TimeToCycles(milliseconds,
                                     (uint32_t)DELAY_MS_PER_SECOND);
    Delay_WaitTotalCycles(total_cycles);
}

void Delay_Cycles(uint32_t cycles)
{
    if (cycles == 0U)
    {
        return;
    }

    if (!Delay_EnsureInitialized())
    {
        return;
    }

    Delay_WaitTotalCycles((uint64_t)cycles);
}

uint32_t Delay_GetCycles(void)
{
    if (!Delay_EnsureInitialized())
    {
        return 0U;
    }

    return DWT->CYCCNT;
}

uint32_t Delay_ElapsedCycles(uint32_t start_cycles)
{
    if (!Delay_EnsureInitialized())
    {
        return 0U;
    }

    /* Unsigned subtraction handles a single 32-bit wrap naturally. */
    return (uint32_t)(DWT->CYCCNT - start_cycles);
}

uint32_t Delay_CyclesToUs(uint32_t cycles)
{
    if (!Delay_EnsureInitialized() || (delay_core_clock_hz == 0U))
    {
        return 0U;
    }

    return (uint32_t)(((uint64_t)cycles * DELAY_US_PER_SECOND) /
                      (uint64_t)delay_core_clock_hz);
}

uint32_t Delay_ElapsedUs(uint32_t start_cycles)
{
    return Delay_CyclesToUs(Delay_ElapsedCycles(start_cycles));
}

uint32_t Delay_GetTickMs(void)
{
    return HAL_GetTick();
}

bool Delay_HasElapsedMs(uint32_t start_ms, uint32_t timeout_ms)
{
    return ((uint32_t)(HAL_GetTick() - start_ms) >= timeout_ms);
}

void DelayTimer_Start(DelayTimerMs *timer, uint32_t period_ms)
{
    if (timer == NULL)
    {
        return;
    }

    timer->start_ms = HAL_GetTick();
    timer->period_ms = period_ms;
}

bool DelayTimer_Expired(const DelayTimerMs *timer)
{
    if (timer == NULL)
    {
        return false;
    }

    return Delay_HasElapsedMs(timer->start_ms, timer->period_ms);
}

void DelayTimer_Restart(DelayTimerMs *timer)
{
    if (timer == NULL)
    {
        return;
    }

    timer->start_ms = HAL_GetTick();
}

bool DelayTimer_ExpiredAndRestart(DelayTimerMs *timer)
{
    if (!DelayTimer_Expired(timer))
    {
        return false;
    }

    DelayTimer_Restart(timer);
    return true;
}

static void Delay_DwtUnlock(void)
{
#if defined(__CORTEX_M) && (__CORTEX_M == 7U)
    *((volatile uint32_t *)DELAY_DWT_LAR_ADDRESS) = DELAY_DWT_UNLOCK_KEY;
#endif
}

static bool Delay_EnsureInitialized(void)
{
    if (delay_initialized)
    {
        return true;
    }

    return Delay_Init();
}

static void Delay_WaitCycleChunk(uint32_t cycles)
{
    const uint32_t start_cycles = DWT->CYCCNT;

    while ((uint32_t)(DWT->CYCCNT - start_cycles) < cycles)
    {
        __NOP();
    }
}

static void Delay_WaitTotalCycles(uint64_t total_cycles)
{
    while (total_cycles != 0ULL)
    {
        const uint32_t chunk =
            (total_cycles > (uint64_t)DELAY_MAX_CYCLE_CHUNK)
                ? DELAY_MAX_CYCLE_CHUNK
                : (uint32_t)total_cycles;

        Delay_WaitCycleChunk(chunk);
        total_cycles -= (uint64_t)chunk;
    }
}

static uint64_t Delay_TimeToCycles(uint32_t value, uint32_t units_per_second)
{
    uint64_t numerator;

    if ((delay_core_clock_hz == 0U) || (units_per_second == 0U))
    {
        return 0ULL;
    }

    /*
     * Round upward so integer conversion cannot make the requested delay
     * shorter than specified.
     */
    numerator = (uint64_t)value * (uint64_t)delay_core_clock_hz;
    return (numerator + (uint64_t)units_per_second - 1ULL) /
           (uint64_t)units_per_second;
}

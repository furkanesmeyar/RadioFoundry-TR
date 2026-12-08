// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The STM32F4's real-time clock (hal_system_t.rtc_get / rtc_set, docs/spec/clock.md 2): the calendar in BCD, 24-hour,
// clocked by the 32.768 kHz LSE crystal through the prescalers 128 x 256 = 1 Hz. The clock counts as set only when
// RTC_BKP18R holds our mark: a calendar some other firmware started (or none, after the backup domain lost power)
// is not a time. RTC_BKP19R is sysboot.c's. The backup domain's write protection (PWR_CR.DBP) stays off once lifted,
// as sysboot.c and crash_stm32.c leave it.
#include "config.h"
#if CONFIG_CLOCK
#include "platform.h"
#include "hal_system.h"
#include "hal_time.h"

#define RTC_MARK	0xC10C0001u	// in RTC_BKP18R: rtc_set wrote this calendar
#define LSE_WAIT_MS	3000u		// the crystal starts within 2 s (datasheet), cold
#define SPIN_LIMIT	200000u

static uint32_t bcd(unsigned v) { return (uint32_t)(((v / 10u) << 4) | (v % 10u)); }
static unsigned unbcd(uint32_t v) { return (unsigned)((v >> 4) * 10u + (v & 15u)); }

static bool spin_until_set(volatile uint32_t *reg, uint32_t mask)
{
	for (uint32_t i = 0; i < SPIN_LIMIT; i++)
		if (*reg & mask)
			return true;
	return false;
}

// Monday 1 .. Sunday 7, as RTC_DR.WDU counts (Sakamoto's method)
static uint32_t weekday(unsigned y, unsigned m, unsigned d)
{
	static const uint8_t t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
	if (m < 3)
		y--;
	unsigned w = (y + y / 4u - y / 100u + y / 400u + t[m - 1] + d) % 7u;	// 0 = Sunday
	return w == 0 ? 7u : w;
}

bool stm32_rtc_get(hal_datetime_t *t)
{
	RCC->APB1ENR |= RCC_APB1ENR_PWREN;
	(void)RCC->APB1ENR;
	if ((RCC->BDCR & RCC_BDCR_RTCEN) == 0 || RTC->BKP18R != RTC_MARK || (RTC->ISR & RTC_ISR_INITS) == 0)
		return false;
	if (!spin_until_set(&RTC->ISR, RTC_ISR_RSF))	// the shadow registers synchronized after a set or a start
		return false;
	// Reading TR freezes DR until DR is read: a second TR equal to the first means the pair is one instant
	for (int k = 0; k < 3; k++) {
		uint32_t tr = RTC->TR, dr = RTC->DR;
		uint32_t tr2 = RTC->TR;
		(void)RTC->DR;
		if (tr != tr2)
			continue;
		t->year = (uint16_t)(2000u + unbcd((dr >> 16) & 0xFFu));
		t->month = (uint8_t)unbcd((dr >> 8) & 0x1Fu);
		t->day = (uint8_t)unbcd(dr & 0x3Fu);
		t->hour = (uint8_t)unbcd((tr >> 16) & 0x3Fu);
		t->min = (uint8_t)unbcd((tr >> 8) & 0x7Fu);
		t->sec = (uint8_t)unbcd(tr & 0x7Fu);
		return true;
	}
	return false;
}

bool stm32_rtc_set(const hal_datetime_t *t)
{
	if (t->year < 2000u || t->year > 2099u || t->month < 1u || t->month > 12u || t->day < 1u || t->day > 31u ||
	    t->hour > 23u || t->min > 59u || t->sec > 59u)
		return false;
	RCC->APB1ENR |= RCC_APB1ENR_PWREN;
	(void)RCC->APB1ENR;
	PWR->CR |= PWR_CR_DBP;
	if ((RCC->BDCR & RCC_BDCR_RTCEN) == 0) {
		// Off: start the crystal and clock the RTC from it. A clock source already chosen can only change through a
		// backup domain reset, which would also clear the crash log's backup SRAM: refuse instead
		uint32_t sel = RCC->BDCR & RCC_BDCR_RTCSEL;
		if (sel != 0 && sel != RCC_BDCR_RTCSEL_0)
			return false;
		RCC->BDCR |= RCC_BDCR_LSEON;
		uint32_t t0 = hal_millis();
		while ((RCC->BDCR & RCC_BDCR_LSERDY) == 0)
			if (hal_millis() - t0 > LSE_WAIT_MS)
				return false;
		RCC->BDCR |= RCC_BDCR_RTCSEL_0 | RCC_BDCR_RTCEN;
	} else if ((RCC->BDCR & RCC_BDCR_RTCSEL) != RCC_BDCR_RTCSEL_0) {
		return false;	// clocked from something else: the prescalers below would be wrong
	}
	RTC->WPR = 0xCAu;
	RTC->WPR = 0x53u;
	RTC->ISR |= RTC_ISR_INIT;
	bool ok = spin_until_set(&RTC->ISR, RTC_ISR_INITF);
	if (ok) {
		if (RTC->PRER != ((127u << 16) | 255u)) {
			RTC->PRER = 255u;		// two writes: the synchronous prescaler first
			RTC->PRER |= 127u << 16;
		}
		RTC->CR &= ~RTC_CR_FMT;			// 24-hour
		RTC->TR = (bcd(t->hour) << 16) | (bcd(t->min) << 8) | bcd(t->sec);
		RTC->DR = (bcd(t->year - 2000u) << 16) | (weekday(t->year, t->month, t->day) << 13) | (bcd(t->month) << 8) |
			  bcd(t->day);
	}
	RTC->ISR &= ~(RTC_ISR_INIT | RTC_ISR_RSF);	// counting again; rtc_get waits for the next synchronization
	RTC->WPR = 0xFFu;
	if (ok)
		RTC->BKP18R = RTC_MARK;
	return ok;
}

#endif

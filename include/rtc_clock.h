#pragma once
/**
 * DS3231 RTC + NTP helper.
 * Hardware RTC stores UTC. Local HH:MM uses the NVS timezone (IANA or POSIX)
 * with automatic DST via ESP TZ rules.
 * Soft-fails if the chip is absent — UI shows "--:--" until system time is valid.
 */

#include <Arduino.h>

namespace lynx {
namespace rtc_clock {

bool begin();
/** True when a DS3231 responded on the bus. */
bool available();

/**
 * Apply timezone for localtime(). Accepts IANA ids (mapped to POSIX) or a raw
 * POSIX TZ string. Persists via nvs::setTimezone when persist=true.
 */
bool applyTimezone(const String& ianaOrPosix, bool persist = true);

/** Current user-facing timezone id (IANA preferred). */
String timezoneId();

/** POSIX TZ string currently applied (for diagnostics). */
String posixTz();

/**
 * When STA is up: SNTP → system UTC → write DS3231 UTC.
 * Safe to call often; rate-limits retries and success intervals.
 */
void loopTick(bool wifiConnected);

/** Force an NTP attempt on the next loopTick (e.g. after Wi‑Fi restored). */
void requestSync();

/** True after at least one successful NTP write this boot (or RTC seeded system time). */
bool timeValid();

/** Fill HH:MM (24h local). Returns false if time unavailable. */
bool formatHm(char* out, size_t outLen);

/** Resolve IANA → POSIX; pass-through for POSIX-looking strings. Empty → default. */
String resolvePosixTz(const String& ianaOrPosix);

}  // namespace rtc_clock
}  // namespace lynx

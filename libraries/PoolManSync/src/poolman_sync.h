#pragma once
/**
 * Recursive application mutex for PoolMan shared modules.
 *
 * FreeRTOS tasks (UI, control, net, BLE, console/LED) call into the same
 * lynx::* APIs. Preferences/NVS, Wi‑Fi manager state, pool outputs, TFT, and
 * RTC are not otherwise thread-safe. Every public module API takes this
 * recursive lock. Blocking HTTPS/OTA copies credentials under the lock, then
 * releases it for the network transfer so the TFT and pumps stay responsive.
 */

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace lynx {
namespace sync {

void begin();

/** Take the recursive app lock (creates it on first use). */
void lock();

/** Release one recursive take. */
void unlock();

/** True when the calling task currently holds the app lock. */
bool heldByCaller();

class AppLock {
 public:
  AppLock() { lock(); }
  ~AppLock() { unlock(); }
  AppLock(const AppLock&) = delete;
  AppLock& operator=(const AppLock&) = delete;
};

/** Drop the lock for a blocking section, then re-take. Nesting-safe. */
class UnlockGuard {
 public:
  UnlockGuard() {
    depth_ = 0;
    while (heldByCaller()) {
      unlock();
      ++depth_;
    }
  }
  ~UnlockGuard() {
    while (depth_ > 0) {
      lock();
      --depth_;
    }
  }
  UnlockGuard(const UnlockGuard&) = delete;
  UnlockGuard& operator=(const UnlockGuard&) = delete;

 private:
  int depth_;
};

}  // namespace sync
}  // namespace lynx

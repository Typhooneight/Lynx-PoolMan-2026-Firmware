#include "poolman_sync.h"

namespace lynx {
namespace sync {
namespace {

SemaphoreHandle_t g_mutex = nullptr;
portMUX_TYPE g_initMux = portMUX_INITIALIZER_UNLOCKED;

void ensure() {
  if (g_mutex != nullptr) {
    return;
  }
  portENTER_CRITICAL(&g_initMux);
  if (g_mutex == nullptr) {
    g_mutex = xSemaphoreCreateRecursiveMutex();
  }
  portEXIT_CRITICAL(&g_initMux);
}

}  // namespace

void begin() { ensure(); }

void lock() {
  ensure();
  if (g_mutex) {
    xSemaphoreTakeRecursive(g_mutex, portMAX_DELAY);
  }
}

void unlock() {
  if (g_mutex) {
    xSemaphoreGiveRecursive(g_mutex);
  }
}

bool heldByCaller() {
  if (g_mutex == nullptr) {
    return false;
  }
  return xSemaphoreGetMutexHolder(g_mutex) == xTaskGetCurrentTaskHandle();
}

}  // namespace sync
}  // namespace lynx

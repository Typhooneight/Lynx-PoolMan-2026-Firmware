#include "nrf24_stub.h"

#include "pins.h"
#include "poolman_sync.h"

namespace lynx {
namespace nrf24 {
namespace {

bool g_ready = false;

}  // namespace

bool beginStub() {
  lynx::sync::AppLock _poolmanLock;
  // PoolMan PCB has no NRF24 footprint in MVP. Keep API parity with LED firmware.
  (void)LYNX_NRF24_CE;
  (void)LYNX_NRF24_CSN;
  (void)LYNX_NRF24_IRQ;
  g_ready = true;
  Serial.println(F("[nrf24] stub only — no radio"));
  return true;
}

bool isStubReady() {
  lynx::sync::AppLock _poolmanLock;
  return g_ready;
}

}  // namespace nrf24
}  // namespace lynx

#include "nrf24_stub.h"

#include "pins.h"

namespace lynx {
namespace nrf24 {
namespace {

bool g_ready = false;

}  // namespace

bool beginStub() {
  // PoolMan PCB has no NRF24 footprint in MVP. Keep API parity with LED firmware.
  (void)LYNX_NRF24_CE;
  (void)LYNX_NRF24_CSN;
  (void)LYNX_NRF24_IRQ;
  g_ready = true;
  Serial.println(F("[nrf24] stub only — no radio"));
  return true;
}

bool isStubReady() {
  return g_ready;
}

}  // namespace nrf24
}  // namespace lynx

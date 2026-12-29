#include "hw_cal.h"

#include "factory_store.h"
#include "poolman_sync.h"

namespace lynx {
namespace hw_cal {

bool begin() {
  lynx::sync::AppLock _poolmanLock;
  // factory_store::begin() is called from setup(); keep this for API parity.
  return factory::begin();
}

bool loadTouch(TouchCal& out) {
  lynx::sync::AppLock _poolmanLock;
  factory::TouchCal cal{};
  if (!factory::loadTouch(cal)) {
    out = {};
    out.valid = false;
    return false;
  }
  out.valid = cal.valid;
  for (int i = 0; i < 5; ++i) {
    out.data[i] = cal.data[i];
  }
  return out.valid;
}

bool saveTouch(const TouchCal& cal) {
  lynx::sync::AppLock _poolmanLock;
  factory::TouchCal f{};
  f.valid = cal.valid;
  for (int i = 0; i < 5; ++i) {
    f.data[i] = cal.data[i];
  }
  return factory::saveTouch(f);
}

void clearTouch() {
  lynx::sync::AppLock _poolmanLock;
  factory::clearTouch();
}

}  // namespace hw_cal
}  // namespace lynx

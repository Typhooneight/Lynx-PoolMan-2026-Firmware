#include "claim_qr.h"

#include "factory_store.h"
#include "poolman_sync.h"

namespace lynx {
namespace claim_qr {

bool hasUrl() {
  lynx::sync::AppLock _poolmanLock;
  return factory::hasProvisioningQr();
}

bool getUrl(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = "";
  if (!factory::getProvisioningQr(out) || out.length() == 0) {
    out = "";
    return false;
  }
  return true;
}

}  // namespace claim_qr
}  // namespace lynx

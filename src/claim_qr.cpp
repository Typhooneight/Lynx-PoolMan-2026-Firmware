#include "claim_qr.h"

#include "factory_store.h"

namespace lynx {
namespace claim_qr {

bool hasUrl() {
  return factory::hasProvisioningQr();
}

bool getUrl(String& out) {
  out = "";
  if (!factory::getProvisioningQr(out) || out.length() == 0) {
    out = "";
    return false;
  }
  return true;
}

}  // namespace claim_qr
}  // namespace lynx

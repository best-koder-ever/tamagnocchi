#include "hal/flashid.h"

#include <hardware/flash.h>

namespace tama {
namespace hal {

FlashId readFlashId() {
  // 0x9F is "read JEDEC ID": one instruction byte, no address. Sixteen bytes is
  // asked for so the leading turnaround byte cannot eat the answer. The SDK's
  // flash_do_cmd parks the SSI, runs from RAM and restores XIP exactly, so
  // nothing here reconfigures the bus by hand.
  uint8_t tx[16] = {};
  uint8_t rx[16] = {};
  tx[0] = 0x9F;
  flash_do_cmd(tx, rx, sizeof tx);
  return decodeJedec(rx, sizeof rx);
}

}  // namespace hal
}  // namespace tama

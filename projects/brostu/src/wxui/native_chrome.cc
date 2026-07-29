#include "brostu.h"

namespace brostu {

void ApplyNativeFrameChrome(wxFrame *frame) {
  if (!frame) {
    return;
  }
  frame->SetBackgroundColour(wxColour(0x69, 0x69, 0x69));
}

bool ApplyNativeStartupWindowBounds(wxFrame *frame) {
  (void)frame;
  return false;
}

} // namespace brostu

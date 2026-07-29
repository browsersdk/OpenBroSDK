#include "brostu.h"

#import <Cocoa/Cocoa.h>

#include <algorithm>

#include <wx/display.h>

namespace brostu {
namespace {

NSWindow *WindowFromFrame(wxFrame *frame) {
  if (!frame) {
    return nil;
  }

  id object = (id)frame->OSXGetViewOrWindow();
  if (!object) {
    return nil;
  }
  if ([object isKindOfClass:[NSWindow class]]) {
    return (NSWindow *)object;
  }
  if ([object respondsToSelector:@selector(window)]) {
    return [object window];
  }
  return nil;
}

CGFloat PositiveInset(CGFloat value) {
  return std::max<CGFloat>(0, value);
}

bool IsDockOrientationBottom() {
  NSDictionary *dockDomain =
      [[NSUserDefaults standardUserDefaults] persistentDomainForName:@"com.apple.dock"];
  NSString *orientation = [dockDomain objectForKey:@"orientation"];
  return !orientation || [orientation isEqualToString:@"bottom"];
}

} // namespace

void ApplyNativeFrameChrome(wxFrame *frame) {
  if (!frame) {
    return;
  }

  frame->SetBackgroundColour(wxColour(0x69, 0x69, 0x69));

  auto *window = WindowFromFrame(frame);
  if (!window) {
    return;
  }

  if (@available(macOS 10.10, *)) {
    window.titlebarAppearsTransparent = YES;
    window.appearance =
        [NSAppearance appearanceNamed:NSAppearanceNameVibrantDark];
  }

  window.backgroundColor =
      [NSColor colorWithCalibratedRed:0x69 / 255.0
                                green:0x69 / 255.0
                                 blue:0x69 / 255.0
                                alpha:1.0];
}

bool ApplyNativeStartupWindowBounds(wxFrame *frame) {
  auto *window = WindowFromFrame(frame);
  if (!frame || !window) {
    return false;
  }
  if (([window styleMask] & NSWindowStyleMaskFullScreen) ==
      NSWindowStyleMaskFullScreen) {
    return true;
  }

  NSScreen *screen = [window screen];
  if (!screen) {
    screen = [NSScreen mainScreen];
  }
  if (!screen) {
    return false;
  }

  const NSRect screenFrame = [screen frame];
  const NSRect visibleFrame = [screen visibleFrame];
  if (NSIsEmptyRect(screenFrame) || NSIsEmptyRect(visibleFrame)) {
    return false;
  }

  const CGFloat dockBottomHeight =
      PositiveInset(NSMinY(visibleFrame) - NSMinY(screenFrame));
  const CGFloat bottomSafetyInset =
      IsDockOrientationBottom() ? (dockBottomHeight > 0 ? 16 : 96) : 0;

  int displayIndex = wxDisplay::GetFromWindow(frame);
  if (displayIndex == wxNOT_FOUND) {
    displayIndex = 0;
  }
  const wxRect clientArea = wxDisplay(displayIndex).GetClientArea();
  if (clientArea.IsEmpty()) {
    return false;
  }

  wxRect target = clientArea;
  target.height = std::max(
      1, target.height - static_cast<int>(bottomSafetyInset));
  // Keep Cocoa and wxWidgets on the same resize path. A raw NSWindow
  // setFrame: leaves the wx client sizer stale until the next native resize.
  frame->SetSize(target);
  frame->SendSizeEvent();
  frame->Layout();
  return true;
}

} // namespace brostu

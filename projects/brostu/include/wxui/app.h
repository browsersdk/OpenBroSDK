#if !defined(__94849B97_66E3_46D8_81B2_8A5AD5D36298__)
#define __94849B97_66E3_46D8_81B2_8A5AD5D36298__

#include <wx/timer.h>

namespace brostu {
class BroStuApp final : public wxui::Application {
public:
  BroStuApp();

  bool OnAppInit() override;
  int OnAppExit() override;

private:
  void ShowStartupFrameLater(const wxui::FrameSpec &frameSpec);
  void OnStartupFrameTimer(wxTimerEvent &event);
  void CreateStartupFrame(const wxui::FrameSpec &frameSpec);

  wxTimer startupFrameTimer_;
  wxui::FrameSpec pendingStartupFrameSpec_;
  bool hasPendingStartupFrame_ = false;
};
} // namespace brostu

/// /*_ Memade®（新生™） _**/
/// /*_ Sat, 25 Apr 2026 03:37:06 GMT _**/
/// /*_____ https://www.skstu.com/ _____ **/
#endif ///__94849B97_66E3_46D8_81B2_8A5AD5D36298__

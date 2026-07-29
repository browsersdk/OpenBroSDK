#pragma once

#include <functional>

#include <wx/timer.h>

namespace wxui {
class Control;
class UIManager;
class Edit;
class Option;
} // namespace wxui

namespace brostu {

/// Init dialog — UI driven by the dialog spec parsed from app.xml.
class InitDialog final : public wxui::Dialog {
public:
  InitDialog(wxWindow *parent, const wxui::DialogSpec &dialogSpec,
             const BroSDK::SDKInit &sdkInit);

  const BroSDK::SDKInit &GetSDKInit() const { return sdk_init_; }

private:
  void BuildLayout();
  void OnInitialize();
  void OnInitializeResult(const BroSDK::Result &result);
  void CollectValues();
  void SetInitializing(bool initializing);
  void EndModalLater(int returnCode);
  void ShowMessageBoxLater(const String &message, const String &title,
                           long style);
  void ScheduleDeferredUiAction(std::function<void()> action);
  void OnDeferredUiTimer(wxTimerEvent &event);

  wxui::DialogSpec dialogSpec_;
  wxui::UIManager *mgr_ = nullptr;
  wxui::Control *okButton_ = nullptr;
  wxui::Control *cancelButton_ = nullptr;
  wxui::Control *statusText_ = nullptr;
  wxTimer deferredUiTimer_;
  std::function<void()> deferredUiAction_;
  BroSDK::SDKInit sdk_init_;
  bool initializing_ = false;
};

} // namespace brostu

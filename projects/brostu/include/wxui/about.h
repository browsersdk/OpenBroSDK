#pragma once

#include <libwxui.hpp>

namespace brostu {

class AboutDialog final : public wxui::Dialog {
public:
  explicit AboutDialog(wxWindow *parent);

private:
  void BuildLayout();

  wxui::UIManager *mgr_ = nullptr;
};

class ThirdPartyDialog final : public wxui::Dialog {
public:
  explicit ThirdPartyDialog(wxWindow *parent);

private:
  void BuildLayout();

  wxui::UIManager *mgr_ = nullptr;
};

} // namespace brostu

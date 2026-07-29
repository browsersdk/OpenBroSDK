#include "brostu.h"

namespace brostu::FontManager {
namespace {

constexpr const char *kDefaultUiFaceName = "";
constexpr double kDefaultUiPointSize = 10.5;
bool g_initialized = false;
std::string g_defaultFaceName = kDefaultUiFaceName;

void ApplyToWindowRecursive(wxWindow *window, const wxFont &font) {
  if (!window) {
    return;
  }

  window->SetFont(font);
  if (auto *manager = dynamic_cast<wxui::UIManager *>(window)) {
    manager->SetUIFont(font);
  }
  for (wxWindowList::compatibility_iterator node =
           window->GetChildren().GetFirst();
       node; node = node->GetNext()) {
    ApplyToWindowRecursive(node->GetData(), font);
  }
}

} // namespace

bool Initialize() {
  if (g_initialized) {
    return true;
  }

  g_initialized = true;
  return true;
}

void SetDefaultFaceName(std::string faceName) {
  if (!faceName.empty()) {
    g_defaultFaceName = std::move(faceName);
  }
}

wxFont DefaultFont() {
  const wxFont systemFont = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
  double pointSize = systemFont.GetFractionalPointSize();
  if (pointSize < kDefaultUiPointSize) {
    pointSize = kDefaultUiPointSize;
  }

  wxFontInfo fontInfo(pointSize);
  fontInfo.Family(wxFONTFAMILY_SWISS)
      .Weight(wxFONTWEIGHT_NORMAL)
      .Style(wxFONTSTYLE_NORMAL)
      .AntiAliased(true);
  if (!g_defaultFaceName.empty()) {
    fontInfo.FaceName(g_defaultFaceName);
  }
  return wxFont(fontInfo);
}

void ApplyToWindow(wxWindow *window) {
  Initialize();
  ApplyToWindowRecursive(window, DefaultFont());
  if (window) {
    window->Layout();
    window->Refresh();
  }
}

} // namespace brostu::FontManager

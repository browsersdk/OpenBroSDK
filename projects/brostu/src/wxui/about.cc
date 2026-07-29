#include "brostu.h"

namespace brostu {

namespace {

std::string L(Localization::TextId id) {
  return Localization::TextUtf8(id);
}

std::string HtmlEscape(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    switch (ch) {
    case '&': out += "&amp;"; break;
    case '<': out += "&lt;"; break;
    case '>': out += "&gt;"; break;
    case '"': out += "&quot;"; break;
    default: out.push_back(ch); break;
    }
  }
  return out;
}

std::string BuildAboutHtml() {
  auto esc = [](Localization::TextId id) { return HtmlEscape(L(id)); };
  return std::string() +
      "<html><body bgcolor=\"#F1F5F9\" text=\"#0F172A\" link=\"#2563EB\">"
      "<font face=\"Microsoft YaHei UI, PingFang SC, Noto Sans CJK SC, sans-serif\" size=\"3\">"
      "<h2><font color=\"#0F172A\">" + esc(Localization::TextId::AboutTitle) + "</font></h2>"
      "<p><font color=\"#334155\">" + esc(Localization::TextId::AboutIntro) + "</font></p>"
      "<h3><font color=\"#1E293B\">" + esc(Localization::TextId::AboutMissionTitle) + "</font></h3>"
      "<table cellpadding=\"4\" cellspacing=\"0\" width=\"100%\">"
      "<tr><td width=\"30%\"><b><font color=\"#2563EB\">" + esc(Localization::TextId::AboutDiagnosticsTitle) + "</font></b></td>"
      "<td><font color=\"#475569\">" + esc(Localization::TextId::AboutDiagnosticsText) + "</font></td></tr>"
      "<tr><td><b><font color=\"#2563EB\">" + esc(Localization::TextId::AboutValidationTitle) + "</font></b></td>"
      "<td><font color=\"#475569\">" + esc(Localization::TextId::AboutValidationText) + "</font></td></tr>"
      "<tr><td><b><font color=\"#2563EB\">" + esc(Localization::TextId::AboutNewFeaturesTitle) + "</font></b></td>"
      "<td><font color=\"#475569\">" + esc(Localization::TextId::AboutNewFeaturesText) + "</font></td></tr>"
      "<tr><td><b><font color=\"#2563EB\">" + esc(Localization::TextId::AboutDeveloperToolTitle) + "</font></b></td>"
      "<td><font color=\"#475569\">" + esc(Localization::TextId::AboutDeveloperToolText) + "</font></td></tr>"
      "</table><br/>"
      "<font color=\"#94A3B8\" size=\"2\">" + esc(Localization::TextId::AboutFooter) + "</font>"
      "</font></body></html>";
}

struct ThirdPartyLibrary {
  const char *logo;
  const char *name;
  const char *scope;
};

std::string LibraryRow(const ThirdPartyLibrary &lib) {
  return std::string() +
      "<tr>"
      "<td width=\"22%\" bgcolor=\"#2B224F\"><font color=\"#FFFFFF\"><b>&nbsp;" +
      HtmlEscape(lib.logo) + "&nbsp;</b></font></td>"
      "<td width=\"30%\"><font color=\"#0F172A\"><b>" + HtmlEscape(lib.name) +
      "</b></font></td>"
      "<td><font color=\"#475569\">" + HtmlEscape(lib.scope) + "</font></td>"
      "</tr>";
}

std::string BuildThirdPartyHtml() {
  const ThirdPartyLibrary libs[] = {
      {"wx", "wxWidgets", "BroSTU desktop UI, native windows, menu, status bar, HTML view"},
      {"UI", "libwxui", "XML-driven BroSTU controls and layout management"},
      {"fmt", "fmt", "String formatting used by BroSTU and libwxui"},
      {"JSON", "RapidJSON", "JSON parsing and generation for runtime requests and responses"},
      {"HTTP", "cpp-httplib", "Local HTTP diagnostics and MCP validation requests"},
      {"SSL", "OpenSSL", "Cryptographic helpers and resource integrity checks"},
      {"DB", "SQLite", "Local BroSTU settings and runtime metadata storage"},
      {"UTF", "utf8cpp", "UTF-8 string handling helpers"},
      {"DL", "dlfcn / dlfcn-win32", "Portable dynamic runtime loading"},
  };

  std::string rows;
  for (const auto &lib : libs) rows += LibraryRow(lib);

  return std::string() +
      "<html><body bgcolor=\"#F1F5F9\" text=\"#0F172A\" link=\"#2563EB\">"
      "<font face=\"Microsoft YaHei UI, PingFang SC, Noto Sans CJK SC, sans-serif\" size=\"3\">"
      "<h2><font color=\"#0F172A\">" +
      HtmlEscape(L(Localization::TextId::ThirdPartyTitle)) + "</font></h2>"
      "<p><font color=\"#334155\">" +
      HtmlEscape(L(Localization::TextId::ThirdPartyIntro)) + "</font></p>"
      "<table cellpadding=\"6\" cellspacing=\"2\" width=\"100%\">" + rows +
      "</table><br/>"
      "<font color=\"#94A3B8\" size=\"2\">" +
      HtmlEscape(L(Localization::TextId::ThirdPartyFooter)) +
      "</font></font></body></html>";
}

wxui::DialogSpec MakeAboutDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "about";
  spec.title = L(Localization::TextId::AboutDialogTitle);
  spec.xml = "about.xml";
  spec.size = wxSize(660, 440);
  spec.center = false;
  return spec;
}

wxui::DialogSpec MakeThirdPartyDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "thirdParty";
  spec.title = L(Localization::TextId::ThirdPartyDialogTitle);
  spec.xml = "about.xml";
  spec.size = wxSize(760, 520);
  spec.center = false;
  return spec;
}

} // namespace

AboutDialog::AboutDialog(wxWindow *parent)
    : wxui::Dialog(parent, MakeAboutDialogSpec(), wxID_ANY,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
  ResourceBundle::ApplyAppIcon(this);
  FontManager::ApplyToWindow(this);
  BuildLayout();
  CentreOnParent();
}

void AboutDialog::BuildLayout() {
  mgr_ = EnsureUiManager();

  std::string contentError;
  if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                           ResourceBundle::LoadBinary, "about.xml",
                           &contentError)) {
    wxLogError("AboutDialog: %s", contentError.c_str());
  }
  FontManager::ApplyToWindow(mgr_);

  if (auto *html =
          dynamic_cast<wxui::HtmlWindow *>(mgr_->FindControl("aboutHtml"))) {
    html->SetPage(BuildAboutHtml());
  }
  if (auto *ok = mgr_->FindControl("btnOk")) {
    ok->SetText(L(Localization::TextId::OkButton));
    ok->Bind("click", [this](const wxui::NotifyEvent &) { EndModal(wxID_OK); });
  }
  if (auto *thirdParty = mgr_->FindControl("btnThirdParty")) {
    thirdParty->SetText(L(Localization::TextId::ThirdPartyButton));
    thirdParty->Bind("click", [this](const wxui::NotifyEvent &) {
      ThirdPartyDialog dlg(this);
      dlg.ShowModal();
    });
  }

  SetClientSize(mgr_->GetPreferredSize(wxSize(660, 440)));
  SetMinSize(GetSize());
  Layout();
  mgr_->SetSize(GetClientSize());
  mgr_->SendSizeEvent();
}

ThirdPartyDialog::ThirdPartyDialog(wxWindow *parent)
    : wxui::Dialog(parent, MakeThirdPartyDialogSpec(), wxID_ANY,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
  ResourceBundle::ApplyAppIcon(this);
  FontManager::ApplyToWindow(this);
  BuildLayout();
  CentreOnParent();
}

void ThirdPartyDialog::BuildLayout() {
  mgr_ = EnsureUiManager();

  std::string contentError;
  if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                           ResourceBundle::LoadBinary, "about.xml",
                           &contentError)) {
    wxLogError("ThirdPartyDialog: %s", contentError.c_str());
  }
  FontManager::ApplyToWindow(mgr_);

  if (auto *html =
          dynamic_cast<wxui::HtmlWindow *>(mgr_->FindControl("aboutHtml"))) {
    html->SetPage(BuildThirdPartyHtml());
  }
  if (auto *thirdParty = mgr_->FindControl("btnThirdParty")) {
    thirdParty->SetVisible(false);
  }
  if (auto *ok = mgr_->FindControl("btnOk")) {
    ok->SetText(L(Localization::TextId::OkButton));
    ok->Bind("click", [this](const wxui::NotifyEvent &) { EndModal(wxID_OK); });
  }

  SetClientSize(mgr_->GetPreferredSize(wxSize(760, 520)));
  SetMinSize(GetSize());
  Layout();
  mgr_->SetSize(GetClientSize());
  mgr_->SendSizeEvent();
}

} // namespace brostu

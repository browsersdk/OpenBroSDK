#include "brostu.h"
#include "storage.h"

namespace brostu {
namespace {

std::string L(Localization::TextId id) {
  return Localization::TextUtf8(id);
}

void LocalizeShellSpec(wxui::AppSpec &spec) {
  spec.name = L(Localization::TextId::AppName);
  spec.frame.title = L(Localization::TextId::AppTitle);
  spec.frame.statusBar.text = L(Localization::TextId::ReadyStatus);
  for (auto &dialog : spec.dialogs) {
    if (dialog.name == "init") {
      dialog.title = L(Localization::TextId::InitDialogTitle);
    }
  }
}

void ApplyStartupWindowBounds(MainFrame *frame) {
  if (!frame) {
    return;
  }

#if defined(__WXMAC__) || defined(__APPLE__) || defined(__OSMAC__)
  if (ApplyNativeStartupWindowBounds(frame)) {
    frame->SyncContentLayoutToClientSize();
    return;
  }
#endif

  frame->Maximize(true);
  frame->SyncContentLayoutToClientSize();
}

} // namespace

BroStuApp::BroStuApp() : startupFrameTimer_(this) {
  Bind(wxEVT_TIMER, &BroStuApp::OnStartupFrameTimer, this,
       startupFrameTimer_.GetId());
}

bool BroStuApp::OnAppInit() {
#if defined(_WIN32)
  setlocale(LC_ALL, ".UTF-8");
#endif
  wxInitAllImageHandlers();

  SetResourceRoot(ResourceBundle::ResourceRoot());
  SetResourceLoader([](const std::string &path, std::string *out) {
    return ResourceBundle::LoadBinary(path, out);
  });

  std::string shellError;
  LoadShellFromResource("app.xml", &shellError);
  if (!shellError.empty()) {
    wxMessageBox(FromUtf8String(shellError), "BroSTU",
                 wxOK | wxICON_ERROR, nullptr);
    return false;
  }
  LocalizeShellSpec(MutableShellSpec());

  if (!GetShellSpec().name.empty()) {
    SetAppName(FromUtf8String(GetShellSpec().name));
  }
  FontManager::SetDefaultFaceName(GetShellSpec().fontFace);

  auto &config = Config::Get();

  FontManager::Initialize();

  String configError;
  if (!config.LoadOrCreate(&configError)) {
    wxMessageBox(
        configError.Wx(),
        Localization::Text(Localization::TextId::ConfigLoadFailedTitle).Wx(),
        wxOK | wxICON_ERROR, nullptr);
    return false;
  }

  wxui::DialogSpec initDialogSpec;
  if (const auto *spec = wxui::FindDialogSpec(GetShellSpec(), "init")) {
    initDialogSpec = *spec;
  } else {
    wxMessageBox("BroSTU app.xml is missing <dialog name=\"init\">.",
                 "BroSTU", wxOK | wxICON_ERROR, nullptr);
    return false;
  }

  InitDialog initDialog(nullptr, initDialogSpec, config.GetSDKInit());
  if (initDialog.ShowModal() != wxID_OK) {
    return false;
  }

  String runtimeDbError;
  if (!config.OpenRuntimeDatabase(BroSDK::Get().GetCachedInitResponse(),
                                  &runtimeDbError)) {
    wxMessageBox(runtimeDbError.Wx(), "BroSTU", wxOK | wxICON_ERROR,
                 nullptr);
    return false;
  }

  wxui::FrameSpec frameSpec = GetShellSpec().frame;
  if (frameSpec.title.empty()) {
    frameSpec.title = ToUtf8String(
        Localization::Text(Localization::TextId::InitDialogTitle));
  }
  ShowStartupFrameLater(frameSpec);
  return true;
}

void BroStuApp::ShowStartupFrameLater(const wxui::FrameSpec &frameSpec) {
  pendingStartupFrameSpec_ = frameSpec;
  hasPendingStartupFrame_ = true;
  startupFrameTimer_.StartOnce(50);
}

void BroStuApp::OnStartupFrameTimer(wxTimerEvent &event) {
  event.Skip(false);
  if (!hasPendingStartupFrame_) {
    return;
  }

  hasPendingStartupFrame_ = false;
  CreateStartupFrame(pendingStartupFrameSpec_);
}

void BroStuApp::CreateStartupFrame(const wxui::FrameSpec &frameSpec) {
  auto *frame = new MainFrame(frameSpec);

  frame->CentreOnScreen();
  SetTopWindow(frame);
  ApplyNativeFrameChrome(frame);
  frame->Show(true);
  ApplyStartupWindowBounds(frame);
  frame->ScheduleStartupLayoutRefreshes();
  frame->CallAfter([frame] {
    ApplyNativeFrameChrome(frame);
    ApplyStartupWindowBounds(frame);
    frame->ScheduleStartupLayoutRefreshes();
  });
}

int BroStuApp::OnAppExit() {
  BroSDK::Get().Shutdown();
  AppDatabase::Get().Close();
  return 0;
}

} // namespace brostu

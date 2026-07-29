#include "brostu.h"

#include <charconv>

namespace brostu {

namespace {
String TrimString(const String &value) {
  std::string text = value.Utf8();
  const auto begin = text.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) {
    return {};
  }
  const auto end = text.find_last_not_of(" \t\r\n");
  return StringFromUtf8(std::string_view(text).substr(begin, end - begin + 1));
}

bool ParsePort(const String &text, long *port) {
  if (!port)
    return false;
  const auto utf8 = text.Utf8();
  const auto *first = utf8.data();
  const auto *last = first + utf8.size();
  auto [ptr, ec] = std::from_chars(first, last, *port);
  return ec == std::errc{} && ptr == last;
}

std::string L(Localization::TextId id) {
  return Localization::TextUtf8(id);
}

} // namespace

// ── Constructor ────────────────────────────────────────────────────────────
InitDialog::InitDialog(wxWindow *parent, const wxui::DialogSpec &dialogSpec,
                       const BroSDK::SDKInit &sdkInit)
    : wxui::Dialog(parent, dialogSpec), dialogSpec_(dialogSpec),
      deferredUiTimer_(this), sdk_init_(sdkInit) {
  Bind(wxEVT_TIMER, &InitDialog::OnDeferredUiTimer, this,
       deferredUiTimer_.GetId());
  ResourceBundle::ApplyAppIcon(this);
  BuildLayout();
  FontManager::ApplyToWindow(this);
  CentreOnScreen();
}

// ── BuildLayout ────────────────────────────────────────────────────────────
void InitDialog::BuildLayout() {
  wxui::ControlFactory::RegisterBuiltins();

  mgr_ = EnsureUiManager();

  std::string contentError;
  if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                           ResourceBundle::LoadBinary, dialogSpec_.xml,
                           &contentError)) {
    wxLogError("InitDialog: %s", contentError.c_str());
  }
  FontManager::ApplyToWindow(mgr_);

  auto setText = [&](const std::string &name, Localization::TextId id) {
    if (auto *ctrl = mgr_->FindControl(name)) {
      ctrl->SetText(L(id));
    }
  };
  setText("sdkPathLabel", Localization::TextId::SdkPathLabel);
  setText("apiBaseUrlLabel", Localization::TextId::ApiBaseUrlLabel);
  setText("workDirLabel", Localization::TextId::WorkDirLabel);
  setText("extsDirLabel", Localization::TextId::ExtsDirLabel);
  setText("logoPathLabel", Localization::TextId::LogoPathLabel);
  setText("portLabel", Localization::TextId::PortLabel);
  setText("autoUpdateKernelLabel",
          Localization::TextId::AutoUpdateKernelLabel);
  setText("autoUpdateKernelDefault",
          Localization::TextId::AutoUpdateKernelDefaultOption);
  setText("autoUpdateKernelOff",
          Localization::TextId::AutoUpdateKernelOffOption);
  setText("autoUpdateKernelOn", Localization::TextId::AutoUpdateKernelOnOption);
  setText("logOptionLabel", Localization::TextId::LogOptionLabel);
  setText("verbose", Localization::TextId::VerboseModeLabel);
  setText("apiKeyLabel", Localization::TextId::ApiKeyLabel);
  setText("userSigLabel", Localization::TextId::UserSigLabel);
  setText("btnOk", Localization::TextId::InitializeButton);
  setText("loginStatus", Localization::TextId::ReadyStatus);

  // ── Pre-fill control values ──────────────────────────────────────────
  auto setEdit = [&](const std::string &name, const String &val) {
    auto *e = dynamic_cast<wxui::Edit *>(mgr_->FindControl(name));
    if (e)
      e->SetValue(std::string_view(val.Utf8()));
  };

  setEdit("sdkLibraryPath", Config::PathToString(sdk_init_.sdkLibraryPath));
  setEdit("sdkApiUrl", sdk_init_.sdkApiUrl);
  setEdit("workDir", Config::PathToString(sdk_init_.workDir));
  setEdit("extsDir", Config::PathToString(sdk_init_.extsDir));
  setEdit("logoPath", Config::PathToString(sdk_init_.logoPath));
  setEdit("port", Format("{}", sdk_init_.port));
  setEdit("apiKey", sdk_init_.apiKey);
  setEdit("userSig", sdk_init_.userSig);

  auto setOption = [&](const std::string &name, bool selected) {
    if (auto *option = dynamic_cast<wxui::Option *>(mgr_->FindControl(name))) {
      option->SetSelected(selected);
    }
  };
  setOption("autoUpdateKernelDefault", sdk_init_.autoUpdateKernel == -1);
  setOption("autoUpdateKernelOff", sdk_init_.autoUpdateKernel == 0);
  setOption("autoUpdateKernelOn", sdk_init_.autoUpdateKernel == 1);
  setOption("verbose", sdk_init_.verbose);

  // ── Bind button events ───────────────────────────────────────────────
  okButton_ = mgr_->FindControl("btnOk");
  if (okButton_) {
    okButton_->Bind("click",
                    [this](const wxui::NotifyEvent &) { OnInitialize(); });
  }
  cancelButton_ = mgr_->FindControl("btnCancel");
  if (cancelButton_) {
    cancelButton_->Bind("click", [this](const wxui::NotifyEvent &) {
      if (initializing_)
        return;
      EndModalLater(wxID_CANCEL);
    });
  }
  statusText_ = mgr_->FindControl("loginStatus");

  // Also allow Escape / window-close to cancel
  Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent &event) {
    if (initializing_) {
      event.Veto();
      return;
    }
    EndModalLater(wxID_CANCEL);
  });
  Bind(wxEVT_SHOW, [this](wxShowEvent &event) {
    event.Skip();
    if (!event.IsShown())
      return;
    CallAfter([this] {
      if (mgr_) {
        mgr_->SetFocusIgnoringChildren();
      }
    });
  });

  if (dialogSpec_.autoSize) {
    SetClientSize(mgr_->GetPreferredSize());
    CentreOnScreen();
  }

  // ── Layout: let UIManager fill the dialog ────────────────────────────
  SetMinSize(GetSize());
  Layout();
  mgr_->SetSize(GetClientSize());
  mgr_->SendSizeEvent();
  SendSizeEvent();
  mgr_->SetFocusIgnoringChildren();
  mgr_->Refresh();
}

// ── CollectValues ──────────────────────────────────────────────────────────
void InitDialog::CollectValues() {
  auto getEdit = [&](const std::string &name) -> String {
    auto *e = dynamic_cast<wxui::Edit *>(mgr_->FindControl(name));
    return e ? TrimString(StringFromUtf8(e->GetValueUtf8())) : String{};
  };

  sdk_init_.sdkLibraryPath = Config::StringToPath(getEdit("sdkLibraryPath"));
  sdk_init_.sdkApiUrl = getEdit("sdkApiUrl");
  sdk_init_.workDir = Config::StringToPath(getEdit("workDir"));
  sdk_init_.extsDir = Config::StringToPath(getEdit("extsDir"));
  sdk_init_.logoPath = Config::StringToPath(getEdit("logoPath"));

  long port = 0;
  ParsePort(getEdit("port"), &port);
  sdk_init_.port = static_cast<uint16_t>(std::clamp<long>(port, 0, 65535));
  sdk_init_.autoUpdateKernel = -1;
  if (auto *off =
          dynamic_cast<wxui::Option *>(mgr_->FindControl("autoUpdateKernelOff"));
      off && off->IsSelected()) {
    sdk_init_.autoUpdateKernel = 0;
  } else if (auto *on = dynamic_cast<wxui::Option *>(
                 mgr_->FindControl("autoUpdateKernelOn"));
             on && on->IsSelected()) {
    sdk_init_.autoUpdateKernel = 1;
  }

  sdk_init_.apiKey = getEdit("apiKey");
  sdk_init_.userSig = getEdit("userSig");

  sdk_init_.debug = false;
  if (auto *v = dynamic_cast<wxui::Option *>(mgr_->FindControl("verbose")))
    sdk_init_.verbose = v->IsSelected();
}

// ── OnInitialize ───────────────────────────────────────────────────────────
void InitDialog::OnInitialize() {
  if (initializing_) {
    return;
  }
  CollectValues();

  if (sdk_init_.sdkLibraryPath.empty()) {
    wxMessageBox(
        Localization::Text(Localization::TextId::MissingSdkPathMessage).Wx(),
        Localization::Text(Localization::TextId::MissingInitParamsTitle).Wx(),
        wxOK | wxICON_WARNING, this);
    return;
  }
  if (sdk_init_.apiKey.empty() && sdk_init_.userSig.empty()) {
    wxMessageBox(
        Localization::Text(Localization::TextId::MissingAuthMessage).Wx(),
        Localization::Text(Localization::TextId::MissingInitParamsTitle).Wx(),
        wxOK | wxICON_WARNING, this);
    return;
  }

  SetInitializing(true);
  BroSDK::Result initResult;
  const bool wasInitialized = BroSDK::Get().IsInitialized();
  if (!BroSDK::Get().InitializeAsync(
          sdk_init_,
          [this](const BroSDK::Result &result) {
            CallAfter([this, result] { OnInitializeResult(result); });
          },
          &initResult)) {
    if (!wasInitialized) {
      BroSDK::Get().ResetInitializationState();
    }
    SetInitializing(false);
    ShowMessageBoxLater(
        initResult.message,
        Localization::Text(Localization::TextId::InitFailedTitle),
        wxOK | wxICON_ERROR);
    return;
  }
}

void InitDialog::OnInitializeResult(const BroSDK::Result &result) {
  if (!initializing_) {
    return;
  }

  if (!result.ok) {
    BroSDK::Get().ResetInitializationState();
    SetInitializing(false);
    ShowMessageBoxLater(
        result.message,
        Localization::Text(Localization::TextId::InitFailedTitle),
        wxOK | wxICON_ERROR);
    return;
  }

  if (result.initResponse.hasPort) {
    sdk_init_.port = result.initResponse.port;
  }

  String saveError;
  if (!Config::Get().Save(sdk_init_, &saveError)) {
    ScheduleDeferredUiAction([this, saveError] {
      wxMessageBox(
          saveError.Wx(),
          Localization::Text(Localization::TextId::ConfigSaveFailedTitle).Wx(),
          wxOK | wxICON_WARNING, this);
      EndModalLater(wxID_OK);
    });
    return;
  }

  EndModalLater(wxID_OK);
}

void InitDialog::SetInitializing(bool initializing) {
  initializing_ = initializing;
  if (okButton_) {
    okButton_->SetEnabled(!initializing);
    okButton_->SetText(initializing
                           ? L(Localization::TextId::InitializingButton)
                           : L(Localization::TextId::InitializeButton));
  }
  if (statusText_) {
    statusText_->SetText(initializing
                             ? L(Localization::TextId::InitializingButton)
                             : L(Localization::TextId::ReadyStatus));
  }
  if (cancelButton_) {
    cancelButton_->SetEnabled(!initializing);
  }
  if (mgr_) {
    mgr_->Refresh();
  }
}

void InitDialog::EndModalLater(int returnCode) {
  ScheduleDeferredUiAction([this, returnCode] {
    if (IsModal()) {
      EndModal(returnCode);
    }
  });
}

void InitDialog::ShowMessageBoxLater(const String &message, const String &title,
                                     long style) {
  ScheduleDeferredUiAction([this, message, title, style] {
    wxMessageBox(message.Wx(), title.Wx(), style, this);
  });
}

void InitDialog::ScheduleDeferredUiAction(std::function<void()> action) {
  deferredUiAction_ = std::move(action);
  deferredUiTimer_.StartOnce(25);
}

void InitDialog::OnDeferredUiTimer(wxTimerEvent &event) {
  event.Skip(false);
  auto action = std::move(deferredUiAction_);
  deferredUiAction_ = nullptr;
  if (action) {
    action();
  }
}

} // namespace brostu

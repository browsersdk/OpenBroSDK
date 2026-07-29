#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <wx/timer.h>

#include "wxui/json_log.h"

class wxWindow;

namespace wxui {
class Combo;
class Control;
class Edit;
class List;
class Option;
class Progress;
class RichEdit;
class TabLayout;
class TreeView;
class UIManager;
} // namespace wxui

namespace brostu {

class MainFrame final : public wxui::SdiFrame {
public:
  explicit MainFrame(const wxui::FrameSpec &frameSpec);
  ~MainFrame() override;
  void RefreshClientChromeLayout();
  void SyncContentLayoutToClientSize();
  void ScheduleStartupLayoutRefreshes();
  void AttachBrowserInstallUi(wxui::UIManager *mgr);
  void AttachBrowserInstallCacheCleanupUi(wxui::UIManager *mgr);
  void PopulateDiagnosticBrowserInstallControls();
  void PopulateBrowserInstallCacheCleanupControls();
  void BindDiagnosticBrowserInstallControls();
  void BindBrowserInstallCacheCleanupControls();

private:
  void ScheduleLayoutRefresh(int delayMs);
  void OnStartupLayoutTimer(wxTimerEvent &event);
  void BuildNativeSystemMenu();
  void BuildContentPanel();
  void BindFrameControls();
  void RegisterCookiesStorageCallback();
  void ApplyPlatformLayoutPolicy();
  void UpdateMainStatus();
  void ApplyContentPreferredSize();
  void RequestUiLayoutRefresh();
  void ApplyLocalization();
  void SetControlText(const std::string &name, Localization::TextId id);
  void SelectNavButton(const std::string &tabName);
  void UpdateNativeFeatureMenuState(const std::string &tabName);
  void UpdateNativeLanguageMenuState();
  void SelectFeaturePage(const std::string &tabName);
  void PopulateDiagnosticsTree();
  void BindDiagnosticsControls();
  void BindDiagnosticNetworkControls();
  void BindDiagnosticEnvironmentControls();
  void BindDiagnosticEnvironmentOperationControls();
  void BindDiagnosticOpenControls();
  void BindDiagnosticCreateControls();
  void PopulateDiagnosticEnvironmentDefaults();
  void PopulateDiagnosticEnvironmentOperationControls();
  void PopulateDiagnosticNetworkControls();
  void PopulateDiagnosticOpenControls();
  void PopulateDiagnosticCreateControls();
  void RestoreSuccessfulParameters();
  void SaveSuccessfulParameters(const std::string &action);
  void UpdateDiagnosticNetworkJson();
  void SetDiagnosticNetworkProgress(int percent, const std::string &status,
                                    const std::string &trace,
                                    bool failed = false);
  void SetDiagnosticNetworkTrace(const std::string &trace, bool failed);
  void UpdateDiagnosticBrowserInstallSelection();
  void UpdateBrowserInstallCacheCleanupSelection();
  void SyncDiagnosticBrowserInstallInstalledCores();
  void RefreshDiagnosticBrowserInstallInstalledCores();
  void OnDiagnosticBrowserInstallRefreshResult(const BroSDK::Result &result);
  void RefreshBrowserInstallCacheCleanupInstalledCores();
  void OnBrowserInstallCacheCleanupRefreshResult(
      const BroSDK::Result &result);
  bool IsDiagnosticBrowserInstallCoreInstalled(
      const BroSDK::InitResponse::BrowserCore &core) const;
  std::vector<BroSDK::InitResponse::BrowserCore>
  GetSortedInstalledBrowserInstallCores() const;
  std::vector<BroSDK::InitResponse::BrowserCore>
  GetSelectedBrowserInstallCacheCleanupCores() const;
  void MarkDiagnosticBrowserInstallCoreInstalled(
      const BroSDK::InitResponse::BrowserCore &core);
  std::string BuildBrowserInstallCacheCleanupRequestJsonFromControls() const;
  void RunBrowserInstallCacheCleanupAction();
  void OnBrowserInstallCacheCleanupResult(const std::string &request,
                                          const BroSDK::Result &result);
  void SetBrowserInstallCacheCleanupBusy(bool busy);
  void SetBrowserInstallCacheCleanupRefreshBusy(bool busy);
  void SetDiagnosticBrowserInstallProgress(int percent,
                                           const std::string &status,
                                           bool failed = false);
  void UpdateDiagnosticEnvironmentOperationJson();
  std::string BuildDiagnosticEnvironmentOperationRequestJsonFromControls()
      const;
  bool BuildDiagnosticEnvironmentOperationRequest(std::string *request,
                                                  std::string *errorMessage)
      const;
  void RunDiagnosticEnvironmentOperationAction();
  void OnDiagnosticEnvironmentOperationResult(const std::string &request,
                                              const BroSDK::Result &result);
  void SetDiagnosticEnvironmentOperationBusy(bool busy);
  void UpdateDiagnosticOpenJson();
  bool ValidateDiagnosticOpenJson(bool format);
  void UpdateDiagnosticCreateJson();
  std::string BuildDiagnosticNetworkRequestJsonFromControls() const;
  std::string BuildDiagnosticBrowserInstallRequestJsonFromControls() const;
  std::vector<BroSDK::InitResponse::BrowserCore>
  GetSelectedDiagnosticBrowserInstallCores() const;
  std::string BuildDiagnosticOpenRequestJsonFromControls() const;
  std::string BuildDiagnosticCreateRequestJsonFromControls() const;
  void SelectDiagnosticTab(const std::string &tabName,
                           const std::string &title);
  void AppendSharedLog(const std::string &source, const std::string &text,
                       const std::string &rawJson = {},
                       JsonLogLevel level = JsonLogLevel::Info);
  void AppendDiagnosticLog(const std::string &text,
                           const std::string &rawJson = {});
  void AppendSdkLog(const BroSDK::LogEvent &event);
  bool BuildDiagnosticEnvironmentRequest(const std::string &action,
                                         std::string *title,
                                         std::string *request,
                                         bool *refreshEnvironmentList,
                                         std::string *errorMessage) const;
  void RunDiagnosticEnvironmentPreparedAction(
      const std::string &action, const std::string &title,
      const std::string &request, bool refreshEnvironmentList,
      bool openRequestUpdated = false, bool cleanupBeforeOpen = false);
  void RunDiagnosticEnvironmentAction(const std::string &action);
  void OnDiagnosticEnvironmentResult(const std::string &action,
                                     const std::string &title,
                                     const std::string &request,
                                     const BroSDK::Result &result,
                                     bool refreshEnvironmentList);
  void SetDiagnosticEnvironmentBusy(bool busy);
  void RunDiagnosticNetworkAction();
  void RunDiagnosticSystemProxyAction();
  void OnDiagnosticNetworkResult(const std::string &request,
                                 const BroSDK::Result &result,
                                 long long elapsedMs,
                                 const std::string &progressTrace);
  void OnDiagnosticSystemProxyResult(const BroSDK::Result &result,
                                     long long elapsedMs);
  void SetDiagnosticNetworkBusy(bool busy);
  void RunDiagnosticBrowserInstallAction();
  void OnDiagnosticBrowserInstallResult(const std::string &request,
                                        const BroSDK::Result &result);
  void OnDiagnosticBrowserInstallEvent(const std::string &payload);
  void SetDiagnosticBrowserInstallBusy(bool busy);
  void SetDiagnosticBrowserInstallRefreshBusy(bool busy);
  void BindCapabilityTestControls();
  bool BuildModuleValidationRequest(const std::string &action,
                                    std::string *title,
                                    std::string *request,
                                    bool *refreshEnvironmentList,
                                    std::string *errorMessage) const;
  void RunModuleValidationAction(const std::string &action);
  void OnModuleValidationResult(const std::string &action,
                                const std::string &title,
                                const std::string &request,
                                const BroSDK::Result &result,
                                bool refreshEnvironmentList);
  void OnModuleValidationEvent(const BroSDK::Result &result);
  void PopulateDefaultModuleRequest();
  void SetModuleBusy(bool busy);
  void SetModuleStatus(const std::string &text);
  void SetModuleRequestText(const std::string &text);
  std::string GetModuleRequestText() const;
  std::string GetModuleEnvId() const;
  std::string GetModuleUrl() const;
  std::string GetModuleToken() const;
  void AppendModuleLog(const std::string &text,
                       const std::string &rawJson = {});
  void AppendCapabilityLog(const std::string &text,
                           const std::string &rawJson = {});
  void BindMcpTestControls();
  void PopulateMcpTestControls();
  bool UpdateMcpToolListFromResponse(const std::string &responseBody);
  void UpdateMcpRequestPreview();
  void UpdateMcpToolArgumentTemplate(bool force);
  bool BuildMcpRequest(const std::string &action, std::string *title,
                       std::string *method, std::string *path,
                       std::string *body, std::string *sessionId,
                       std::string *protocolVersion,
                       std::string *errorMessage) const;
  void RunMcpDeterministicSuite(const std::string &suite);
  void OnMcpDeterministicResult(
      const std::string &suite, bool ok, const std::string &summary,
      const std::string &reportJson, const std::string &reportPath,
      const std::vector<std::vector<std::string>> &caseRows,
      const std::vector<std::string> &caseDetails);
  void RenderMcpDeterministicRows();
  void ShowMcpSelectedCaseDetail();
  void GenerateMcpFixtureAction();
  void CopyMcpReportToClipboard();
  void OpenMcpReportLocation();
  void StopMcpDeterministicSuite();
  void RunMcpTestAction(const std::string &action);
  void RunMcpScriptAction();
  void OnMcpTestResult(const std::string &action, const std::string &title,
                       const std::string &method, const std::string &path,
                       const std::string &requestBody,
                       const std::string &requestSessionId,
                       const std::string &requestProtocolVersion, bool ok,
                       int status, const std::string &responseBody,
                       const std::string &responseSessionId,
                       const std::string &responseProtocolVersion,
                       const std::string &errorMessage);
  void OnMcpScriptResult(const std::string &commandPreview, int exitCode,
                         const std::string &output,
                         const std::string &errorMessage);
  void SetMcpTestBusy(bool busy);
  void SetMcpTestStatus(const std::string &text);
  std::string GetMcpEnvId() const;
  std::string GetMcpSessionId() const;
  std::string GetMcpProtocolVersion() const;
  std::string GetMcpManualScope() const;
  std::string GetMcpToolName() const;
  std::string GetMcpArgumentsText() const;
  std::string GetMcpSuiteName() const;
  std::string GetMcpUploadFixturePath() const;
  std::string GetMcpScriptPath() const;
  std::string GetMcpScriptArgumentsText() const;
  void RefreshEnvironmentList();
  void UpdateEnvironmentInitEcho();
  void OpenWorkDir();
  void ShowUserSigRefreshDialog();
  void RunUserSigRefresh(const std::string &request);
  void OnUserSigRefreshResult(const std::string &request,
                              const BroSDK::Result &result);
  void SetUserSigRefreshBusy(bool busy);
  void ShowSdkInitEchoDialog();
  void ShowSdkInfoEchoDialog();
  void ShowSdkBrowserInfoEchoDialog();
  void ShowBrowserInstallDialog();
  void ShowBrowserInstallCacheCleanupDialog();
  void ShowEnvironmentCreateDialog();
  void ShowEnvironmentCleanupDialog();
  void OnEnvironmentListResult(int requestedPage,
                               const std::string &requestedSearchEnvId,
                               const std::string &request,
                               const BroSDK::Result &result);
  void SyncEnvironmentCacheWithOnline(bool force, bool userInitiated);
  void RememberCreatedEnvironment(const std::string &request,
                                  const BroSDK::Result &result);
  void ChangeEnvironmentListPage(int delta);
  void SearchEnvironmentListByEnvId();
  void ClearEnvironmentListSearch();
  std::string BuildEnvironmentListRequestJson(int page, int pageSize) const;
  enum class EnvironmentListActionKind { Open, Close, Opening, Closing };
  struct EnvironmentListActionState {
    EnvironmentListActionKind kind = EnvironmentListActionKind::Open;
    int progress = -1;
    std::string text;
  };
  void OnEnvironmentListItemActivated(int rowIndex);
  void OnEnvironmentListItemClicked(int rowIndex, const std::string &column);
  void OnEnvironmentListActionButton(int rowIndex);
  void ToggleEnvironmentListBatchOpenSelection(int rowIndex);
  void ToggleEnvironmentListCleanUserDataSelection(int rowIndex);
  void RunEnvironmentListBatchOpen();
  void ShowEnvironmentListContextMenu(int rowIndex, int x, int y);
  void RunEnvironmentListOperation(const std::string &action, int rowIndex);
  void RunEnvironmentListEnvCheck(int rowIndex);
  void RequestAndShowEnvironmentInfoDialog(int rowIndex);
  void ShowEnvironmentCookiesDialog(const std::string &envId,
                                    const std::string &name);
  void ShowEnvironmentCookieEditorDialog(const std::string &envId,
                                         const std::string &name);
  void RenderEnvironmentListRows();
  void MarkEnvironmentOperated(const std::string &envId);
  void PromoteEnvironmentRow(const std::string &envId);
  bool RemoveEnvironmentFromList(const std::string &envId);
  void ForgetDestroyedEnvironment(const std::string &envId);
  std::vector<std::size_t> BuildEnvironmentListVisibleDataColumns() const;
  void ApplyEnvironmentListHeaderColumns(
      const std::vector<std::size_t> &visibleColumns);
  std::string EnvironmentListDisplayColumnValue(
      const std::vector<std::string> &row, std::size_t column) const;
  EnvironmentListActionState GetEnvironmentListActionState(
      const std::vector<std::string> &row) const;
  std::string EnvironmentListActionText(
      const std::vector<std::string> &row) const;
  void SetEnvironmentRuntimeState(const std::string &envId, int status,
                                  int progress,
                                  const std::string &statusName);
  void UpdateEnvironmentRuntimeFromSdkEvent(const std::string &payload);

  void OnAbout();
  void OnThirdParty();
  void SetLanguage(Localization::Language language);
  void OnCloseWindow(wxCloseEvent &event);
  bool IsShutdownRequested() const;
  void JoinEnvironmentCacheSyncThread();
  template <class Fn>
  static void CallAfterIfAlive(
      const std::shared_ptr<std::atomic_bool> &asyncUiEnabled, Fn &&fn);

  wxui::UIManager *uiMgr_ = nullptr;
  wxui::TabLayout *mainTabs_ = nullptr;
  wxui::Control *xmlFrameNav_ = nullptr;
  wxui::Option *navBasicFeatures_ = nullptr;
  wxui::Option *navCapabilityTests_ = nullptr;
  wxui::Option *navDiagnostics_ = nullptr;
  wxui::Option *navNewFeatures_ = nullptr;
  wxui::Option *navDeveloperTools_ = nullptr;
  wxui::TreeView *diagnosticsTree_ = nullptr;
  wxui::TabLayout *diagnosticsTabs_ = nullptr;
  wxui::List *sharedLog_ = nullptr;
  wxui::Edit *sharedLogSearchEdit_ = nullptr;
  wxui::Option *sharedLogReportOnlyOption_ = nullptr;
  wxui::Control *sharedLogStatusLabel_ = nullptr;
  wxui::Control *diagnosticTitleLabel_ = nullptr;
  wxui::Control *diagnosticStatusLabel_ = nullptr;
  wxui::Progress *diagNetDiagProgress_ = nullptr;
  wxui::Control *diagNetDiagProgressPercentLabel_ = nullptr;
  wxui::Control *diagNetDiagProgressLabel_ = nullptr;
  wxui::RichEdit *diagNetDiagTrace_ = nullptr;
  wxui::List *diagBrowserInstallCoreList_ = nullptr;
  wxui::Progress *diagBrowserInstallProgress_ = nullptr;
  wxui::Control *diagBrowserInstallProgressPercentLabel_ = nullptr;
  wxui::Control *diagBrowserInstallProgressLabel_ = nullptr;
  wxui::UIManager *browserInstallDialogMgr_ = nullptr;
  wxui::UIManager *browserInstallCacheCleanupDialogMgr_ = nullptr;
  wxui::List *browserInstallCacheCleanupCoreList_ = nullptr;
  wxui::Option *browserInstallCacheCleanupAllOption_ = nullptr;
  wxui::Option *browserInstallCacheCleanupSelectedOption_ = nullptr;
  wxui::Control *browserInstallCacheCleanupStatusLabel_ = nullptr;
  wxui::Combo *diagEnvCommandMethodCombo_ = nullptr;
  wxui::RichEdit *diagEnvCommandParamsEditor_ = nullptr;
  wxui::RichEdit *diagEnvCommandRequestEditor_ = nullptr;
  wxui::RichEdit *diagEnvCommandResultEditor_ = nullptr;
  wxui::Edit *moduleEnvIdEdit_ = nullptr;
  wxui::Edit *moduleUrlEdit_ = nullptr;
  wxui::Edit *moduleTokenEdit_ = nullptr;
  wxui::RichEdit *moduleRequestEditor_ = nullptr;
  wxui::RichEdit *moduleResultLog_ = nullptr;
  wxui::Control *moduleStatusLabel_ = nullptr;
  std::vector<wxui::Control *> moduleActionButtons_;
  wxui::Edit *mcpEnvIdEdit_ = nullptr;
  wxui::Edit *mcpSessionIdEdit_ = nullptr;
  wxui::Combo *mcpSuiteCombo_ = nullptr;
  wxui::Edit *mcpUploadFixtureEdit_ = nullptr;
  wxui::List *mcpCaseList_ = nullptr;
  wxui::RichEdit *mcpCaseDetailEditor_ = nullptr;
  wxui::Combo *mcpManualScopeCombo_ = nullptr;
  wxui::Control *mcpMatrixSummaryLabel_ = nullptr;
  wxui::Option *mcpFailedOnlyOption_ = nullptr;
  wxui::Combo *mcpToolCombo_ = nullptr;
  wxui::RichEdit *mcpArgumentsEditor_ = nullptr;
  wxui::Edit *mcpScriptPathEdit_ = nullptr;
  wxui::RichEdit *mcpScriptArgsEditor_ = nullptr;
  wxui::RichEdit *mcpRequestEditor_ = nullptr;
  wxui::RichEdit *mcpResponseEditor_ = nullptr;
  wxui::Control *mcpStatusLabel_ = nullptr;
  std::vector<wxui::Control *> mcpActionButtons_;
  wxui::List *environmentList_ = nullptr;
  wxui::Control *environmentInitEchoLabel_ = nullptr;
  wxui::Control *environmentListStatus_ = nullptr;
  wxui::Control *environmentListPageInfo_ = nullptr;
  wxui::Edit *environmentSearchEnvIdEdit_ = nullptr;
  wxui::Control *prevEnvironmentPageButton_ = nullptr;
  wxui::Control *nextEnvironmentPageButton_ = nullptr;
  wxui::Control *environmentSearchButton_ = nullptr;
  wxui::Control *environmentClearSearchButton_ = nullptr;
  wxui::Control *environmentSyncButton_ = nullptr;
  wxui::Control *environmentBatchOpenButton_ = nullptr;
  wxui::Control *userSigRefreshButton_ = nullptr;
  wxui::FrameSpec frameSpec_;
  std::unordered_map<std::string, int> menuIds_;
  std::vector<wxTimer *> startupLayoutTimers_;
  int environmentListPage_ = 1;
  int environmentListTotalPages_ = 1;
  int environmentListTotalCount_ = 0;
  int environmentListPageSize_ = 20;
  std::string environmentListSearchEnvId_;
  std::vector<std::vector<std::string>> environmentListRows_;
  std::vector<std::string> environmentListRawJsonRows_;
  std::unordered_set<std::string> environmentBatchOpenEnvIds_;
  std::unordered_set<std::string> environmentCleanBeforeOpenEnvIds_;
  struct EnvironmentRuntimeState {
    int status = -1;
    int progress = -1;
    std::string statusName;
  };
  std::unordered_map<std::string, EnvironmentRuntimeState>
      environmentRuntimeStates_;
  bool moduleActionRunning_ = false;
  bool mcpActionRunning_ = false;
  std::vector<std::vector<std::string>> mcpCaseRows_;
  std::vector<std::string> mcpCaseDetails_;
  std::vector<std::size_t> mcpVisibleCaseDetailIndices_;
  std::string mcpDeterministicReportJson_;
  std::string mcpDeterministicReportPath_;
  std::shared_ptr<std::atomic_bool> mcpDeterministicCancel_;
  std::unordered_map<std::string, std::string> mcpSessionByScope_;
  std::unordered_map<std::string, std::string> mcpProtocolByScope_;
  bool userSigRefreshRunning_ = false;
  bool environmentListLoading_ = false;
  bool environmentCacheSyncRunning_ = false;
  bool environmentCacheSynced_ = false;
  bool contentPreferredSizeApplied_ = false;
  bool diagnosticEnvironmentActionRunning_ = false;
  bool diagnosticEnvironmentOperationRunning_ = false;
  bool diagnosticNetworkActionRunning_ = false;
  bool diagnosticSystemProxyActionRunning_ = false;
  bool diagnosticBrowserInstallActionRunning_ = false;
  bool diagnosticBrowserInstallRefreshRunning_ = false;
  bool browserInstallCacheCleanupActionRunning_ = false;
  bool browserInstallCacheCleanupRefreshRunning_ = false;
  std::atomic_bool closeInProgress_ = false;
  std::atomic_bool closeDestroying_ = false;
  std::atomic_bool shutdownRequested_ = false;
  std::shared_ptr<std::atomic_bool> frameAlive_ =
      std::make_shared<std::atomic_bool>(true);
  std::shared_ptr<std::atomic_bool> asyncUiEnabled_ =
      std::make_shared<std::atomic_bool>(true);
  std::thread environmentCacheSyncThread_;
  std::vector<BroSDK::InitResponse::BrowserCore>
      diagnosticBrowserInstallAvailableCores_;
  std::vector<BroSDK::InitResponse::BrowserCore>
      diagnosticBrowserInstallInstalledCores_;
  std::vector<BroSDK::InitResponse::BrowserCore>
      diagnosticBrowserInstallActiveCores_;
  std::unordered_map<std::string, int> diagnosticBrowserInstallProgressByCore_;
  std::string mcpSessionId_;
  std::vector<wxui::Control *> diagnosticEnvironmentActionButtons_;
  std::vector<wxui::Control *> diagnosticEnvironmentOperationButtons_;
  std::vector<wxui::Control *> diagnosticNetworkActionButtons_;
  std::vector<wxui::Control *> diagnosticBrowserInstallActionButtons_;
  std::vector<wxui::Control *> diagnosticBrowserInstallRefreshButtons_;
  std::vector<wxui::Control *> browserInstallCacheCleanupActionButtons_;
  std::vector<wxui::Control *> browserInstallCacheCleanupRefreshButtons_;
  JsonLogListController sharedLogController_;
};

} // namespace brostu

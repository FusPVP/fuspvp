#include <cwctype>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <chrono>
#include <thread>

#include <shlobj.h>

#include <spdlog/spdlog.h>

#include <DInputHook.hpp>
#include <Filesystem.hpp>
#include <MyChromiumApp.h>

// https://stackoverflow.com/questions/440133/how-do-i-create-a-random-alpha-numeric-string-in-c
namespace {
std::string random_string(std::string::size_type length)
{
  static auto& chrs = "0123456789"
                      "abcdefghijklmnopqrstuvwxyz"
                      "ABCDEFGHIJKLMNOPQRSTUVWXYZ";

  thread_local static std::mt19937 rg{ std::random_device{}() };
  thread_local static std::uniform_int_distribution<std::string::size_type>
    pick(0, sizeof(chrs) - 2);

  std::string s;

  s.reserve(length);

  while (length--)
    s += chrs[pick(rg)];

  return s;
}

std::string PathVerifyNoIncompatibleEntries()
{
  std::vector<char> pathBuf;
  pathBuf.resize(GetEnvironmentVariableA("PATH", nullptr, 0));
  if (pathBuf.empty()) {
    return fmt::format(
      "GetEnvironmentVariableA(PATH) failed: win32 error code {}",
      GetLastError());
  }
  size_t pathLen = GetEnvironmentVariableA("PATH", &pathBuf[0],
                                           static_cast<DWORD>(pathBuf.size()));
  std::transform(pathBuf.begin(), pathBuf.end(), pathBuf.begin(),
                 [](auto c) { return std::tolower(c, std::locale()); });
  std::string_view pathSv =
    std::string_view{ pathBuf.begin(), pathBuf.begin() + pathLen };

  bool nirnLabPresent = pathSv.find("nirnlab") != std::string_view::npos;
  if (nirnLabPresent) {
    return fmt::format("nirnlab substring present in PATH: {}", pathSv);
  }
  return "";
}
}

namespace CEFUtils {
MyChromiumApp::MyChromiumApp(
  std::unique_ptr<RenderProvider> apRenderProvider,
  std::shared_ptr<ProcessMessageListener> onProcessMessage_,
  std::wstring aProcessName) noexcept
  : m_pBrowserProcessHandler(new MyBrowserProcessHandler)
  , m_pRenderProvider(std::move(apRenderProvider))
  , onProcessMessage(onProcessMessage_)
  , m_processName(std::move(aProcessName))
{
}

void MyChromiumApp::Initialize(bool initChromium) noexcept
{
  if (m_pGameClient)
    return;

  m_pGameClient =
    new OverlayClient(m_pRenderProvider->Create(), onProcessMessage);

  if (initChromium == false)
    return;

  CefMainArgs args(GetModuleHandleA(nullptr));

  const auto currentPath = std::filesystem::current_path();

  CefSettings settings;

  settings.no_sandbox = true;
  settings.multi_threaded_message_loop = true;
  settings.windowless_rendering_enabled = true;

#ifdef DEBUG
  settings.log_severity = LOGSEVERITY_VERBOSE;
#else
  settings.log_severity = LOGSEVERITY_VERBOSE;
  settings.remote_debugging_port = 9000;
#endif

  // We want different CEFTemp paths for the different game installations
  size_t hash =
    std::hash<std::wstring>{}(std::filesystem::current_path().wstring());

  auto ceftempPath = std::filesystem::temp_directory_path() /
    L"Skyrim Platform" / (L"CEFTemp" + std::to_wstring(hash));
  auto logPath = ceftempPath / L"cef_debug.log";
  spdlog::info("browser (tilted): cache path is {}", ceftempPath.string());
  spdlog::info("browser (tilted): debug log path is {}", logPath.string());

  auto showError = [&](std::string msg) {
    msg += "\nPossible reasons:";
    msg += "\n1. Installed Skyrim Together. It conflicts with Skyrim Platform";
    msg += "\n2. Installed Nirnlab UI - move SKSE/Plugins/NirnLabUIPlugin.dll "
           "somewhere else if it exists";
    msg += "\nTry checking these logs:";
    msg += "\n- Documents/My Games/Skyrim.INI/SKSE/skyrim-platform.log";
    msg += "\n- " + logPath.string();
    MessageBoxA(0, msg.c_str(), "Error", MB_ICONERROR);
  };

  CefString(&settings.log_file).FromWString(logPath.wstring());
  CefString(&settings.cache_path).FromWString(ceftempPath.wstring());

  CefString(&settings.browser_subprocess_path)
    .FromWString(currentPath / m_processName);

  CefString(&settings.resources_dir_path)
    .FromWString(currentPath / "Data" / "Platform" / "Distribution" / "CEF");
  CefString(&settings.locales_dir_path)
    .FromWString(currentPath / "Data" / "Platform" / "Distribution" / "CEF" /
                 "locales");

  if (auto msg = PathVerifyNoIncompatibleEntries(); !msg.empty()) {
    spdlog::error(msg);
    showError(
      "Your PATH environment variable contains incompatible entries\n" + msg);
    return;
  }

  if (!CefInitialize(args, settings, this, nullptr)) {
    showError("CefInitialize failed");
    return;
  }

  CefBrowserSettings browserSettings{};

  browserSettings.windowless_frame_rate = 60;

  CefWindowInfo info;
  info.SetAsWindowless(m_pRenderProvider->GetWindow());

  if (!CefBrowserHost::CreateBrowser(info, m_pGameClient.get(),
                                     L"file:///Data/Platform/UI/index.html",
                                     browserSettings, nullptr, nullptr)) {

    showError("CreateBrowser failed");
  }
}

void MyChromiumApp::ExecuteAsync(
  const std::string& acFunction,
  const CefRefPtr<CefListValue>& apArguments) const noexcept
{
  if (!m_pGameClient)
    return;

  auto pMessage = CefProcessMessage::Create("browser-event");
  auto pArguments = pMessage->GetArgumentList();

  const auto pFunctionArguments =
    apArguments ? apArguments : CefListValue::Create();

  pArguments->SetString(0, acFunction);
  pArguments->SetList(1, pFunctionArguments);

  auto pBrowser = m_pGameClient->GetBrowser();
  if (pBrowser) {
    pBrowser->GetMainFrame()->SendProcessMessage(PID_RENDERER, pMessage);
  }
}

void MyChromiumApp::InjectKey(const cef_key_event_type_t aType,
                              const uint32_t aModifiers, const uint16_t aKey,
                              const uint16_t aScanCode) const noexcept
{
  if (m_pGameClient && m_pGameClient->IsReady()) {
    CefKeyEvent ev;

    ev.type = aType;
    ev.modifiers = aModifiers;
    ev.windows_key_code = aKey;
    ev.native_key_code = aScanCode;

    m_pGameClient->GetBrowser()->GetHost()->SendKeyEvent(ev);
  }
}

void MyChromiumApp::InjectMouseButton(const uint16_t aX, const uint16_t aY,
                                      const cef_mouse_button_type_t aButton,
                                      const bool aUp,
                                      const uint32_t aModifier) const noexcept
{
  if (m_pGameClient && m_pGameClient->IsReady()) {
    CefMouseEvent ev;

    ev.x = aX;
    ev.y = aY;
    ev.modifiers = aModifier;

    m_pGameClient->GetBrowser()->GetHost()->SendMouseClickEvent(ev, aButton,
                                                                aUp, 1);
  }
}

void MyChromiumApp::InjectMouseMove(const float aX, const float aY,
                                    const uint32_t aModifier,
                                    bool isBrowserFocused) const noexcept
{
  std::string url;
  {
    std::lock_guard l(share.m);
    url = share.url;
  }

  if (m_pGameClient && m_pGameClient->IsReady()) {
    thread_local clock_t g_lastExecute = 0;
    if (clock() - g_lastExecute > CLOCKS_PER_SEC) {
      g_lastExecute = clock();
      bool urlChanged = false;
      {
        std::lock_guard l(share2.m);
        std::swap(urlChanged, share2.urlChanged);
      }

      if (urlChanged) {
        if (url.size() > 0) {
          m_pGameClient->GetBrowser()->GetMainFrame()->LoadURL(url);
        } else {
          m_pGameClient->GetBrowser()->GetMainFrame()->LoadURL(
            "file:///Data/Platform/UI/index.html");
        }
      }
    }

    CefMouseEvent ev;

    ev.x = aX;
    ev.y = aY;
    ev.modifiers = aModifier;

    m_pGameClient->GetMyRenderHandler()->SetCursorLocation(aX, aY);

    if (isBrowserFocused && aX >= 0 && aY >= 0)
      m_pGameClient->GetBrowser()->GetHost()->SendMouseMoveEvent(ev, false);
  }
}

void MyChromiumApp::InjectMouseWheel(const uint16_t aX, const uint16_t aY,
                                     const int16_t aDelta,
                                     const uint32_t aModifier) const noexcept
{
  if (m_pGameClient && m_pGameClient->IsReady()) {
    CefMouseEvent ev;

    ev.x = aX;
    ev.y = aY;
    ev.modifiers = aModifier;

    m_pGameClient->GetBrowser()->GetHost()->SendMouseWheelEvent(ev, 0, aDelta);
  }
}

void MyChromiumApp::ExecuteJavaScript(const std::string& src) const noexcept
{
  if (m_pGameClient && m_pGameClient->IsReady()) {
    m_pGameClient->GetBrowser()->GetMainFrame()->ExecuteJavaScript(
      src, "my mind", 0);
  }
}

bool MyChromiumApp::LoadUrl(const char* url) noexcept
{
  {
    std::lock_guard l(share.m);
    share.url = url;
  }
  {
    std::lock_guard l(share2.m);
    share2.urlChanged = true;
  }
  return true;
}

// FusPvP: after the character selection (browser focused in the main menu),
// the game came back from loading with a dead keyboard (the mouse kept
// working) until its window was deactivated and reactivated (alt+tab). Do
// the same automatically, several times while the game loads.
// Exclusive fullscreen: NO message at all. Fake (de)activation messages sent to an
// exclusive fullscreen window during the load first made it blink, then
// froze the whole desktop (black screen, busy cursor, foreground lost:
// skyrim-platform.log of 25/11/2026 showed SendMessage blocked 7 s then 30 s).
// There, only the input re-acquisition done in RunTasks remains.
// Windowed / borderless: the full cycle, with a timeout so a busy game never
// blocks us.

// Exclusive fullscreen = "bFull Screen=1" in SkyrimPrefs.ini (bBorderless
// only applies to windowed mode). Borderless "fullscreen" is a normal window:
// the (de)activation cycle is safe there.
static bool FuspvpExclusiveFullscreen()
{
  wchar_t docs[MAX_PATH];
  if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs))) {
    return true; // unknown: never risk it
  }
  std::wstring prefs = std::wstring(docs) +
    L"\\My Games\\Skyrim Special Edition\\SkyrimPrefs.ini";
  return GetPrivateProfileIntW(L"Display", L"bFull Screen", 1, prefs.c_str()) != 0;
}

void FuspvpRefreshKeyboardFocus()
{
  std::thread([] {
    int elapsed = 0;
    for (int delayMs : { 1000, 4000, 8000, 14000 }) {
      std::this_thread::sleep_for(std::chrono::milliseconds(delayMs - elapsed));
      elapsed = delayMs;
      HWND game = FindWindowW(L"Skyrim Special Edition", nullptr);
      if (!game || GetForegroundWindow() != game) {
        spdlog::info("FusPvP: keyboard refresh skipped ({} ms, game window {} foreground {})",
                     delayMs, (void*)game, (void*)GetForegroundWindow());
        continue; // the player switched to another window: leave it alone
      }
      if (FuspvpExclusiveFullscreen()) {
        spdlog::info("FusPvP: keyboard refresh skipped ({} ms, exclusive fullscreen)", delayMs);
        return; // never touch an exclusive fullscreen window (see above)
      }
      auto send = [game](UINT msg, WPARAM wp) {
        DWORD_PTR result = 0;
        return SendMessageTimeoutW(game, msg, wp, 0, SMTO_ABORTIFHUNG, 500, &result) != 0;
      };
      bool ok = send(WM_ACTIVATEAPP, FALSE) && send(WM_ACTIVATE, WA_INACTIVE);
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      ok = send(WM_ACTIVATEAPP, TRUE) && send(WM_ACTIVATE, WA_ACTIVE) && ok;
      spdlog::info("FusPvP: keyboard focus refreshed ({} ms, windowed, {})", delayMs,
                   ok ? "ok" : "timeout");
    }
  }).detach();
}

void MyChromiumApp::RunTasks()
{
  if (m_pGameClient && m_pGameClient->IsReady()) {
    bool isBrowserFocused = CEFUtils::DInputHook::ChromeFocus();

    int isFocusedInt = isBrowserFocused ? 1 : 0;
    if (isFocusedInt != m_wasFocused) {
      m_wasFocused = isFocusedInt;
      m_pGameClient->GetBrowser()->GetHost()->SetFocus(isBrowserFocused);
      spdlog::info("FusPvP: browser focus -> {}", isBrowserFocused);
      // FusPvP: the browser swallowed keyboard/mouse events while focused (e.g.
      // character selection, chat): the game could keep a stale input state
      // and ignore the player until alt+tab. Re-acquire the input devices when
      // the browser gives focus back, like alt+tab does.
      if (!isBrowserFocused) {
        CEFUtils::DInputHook::Get().Unacquire();
        CEFUtils::DInputHook::Get().Acquire();
      }
    }
  }
}

void MyChromiumApp::OnBeforeCommandLineProcessing(
  const CefString& aProcessType, CefRefPtr<CefCommandLine> aCommandLine)
{
  // FusPvP: in-game proximity voice chat runs in the browser.
  //  - microphone access without a permission prompt (none can be shown);
  //  - audio playback without a prior user gesture;
  //  - the FusPvP UI page (http://<server-ip>:3000) treated as a secure
  //    context: getUserMedia, AudioWorklet and WebCodecs require one.
  aCommandLine->AppendSwitch("enable-media-stream");
  aCommandLine->AppendSwitchWithValue("autoplay-policy",
                                      "no-user-gesture-required");

  std::string origins = "http://127.0.0.1:3000,http://localhost:3000";
  std::ifstream settings("Data/Platform/Plugins/skymp5-client-settings.txt");
  if (settings) {
    std::string text((std::istreambuf_iterator<char>(settings)),
                     std::istreambuf_iterator<char>());
    auto key = text.find("\"server-ip\"");
    if (key != std::string::npos) {
      auto open = text.find('"', text.find(':', key) + 1);
      auto close =
        open == std::string::npos ? open : text.find('"', open + 1);
      if (close != std::string::npos) {
        origins +=
          ",http://" + text.substr(open + 1, close - open - 1) + ":3000";
      }
    }
  }
  aCommandLine->AppendSwitchWithValue(
    "unsafely-treat-insecure-origin-as-secure", origins);
  spdlog::info("FusPvP: CEF media enabled, secure origins {}", origins);
}
}

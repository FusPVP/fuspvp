#include <set>
#include "DevApi.h"
#include "FileUtils.h"
#include "InvalidArgumentException.h"
#include "NullPointerException.h"
#include "PapyrusTESModPlatform.h"
#include "Settings.h"
#include "Validators.h"

DevApi::NativeExportsMap DevApi::nativeExportsMap;

namespace {
bool CreateDirectoryRecursive(const std::string& dirName, std::error_code& err)
{
  err.clear();
  if (!std::filesystem::create_directories(dirName, err)) {
    if (std::filesystem::exists(dirName)) {
      // The folder already exists:
      err.clear();
      return true;
    }
    return false;
  }
  return true;
}
}

Napi::Value DevApi::Require(
  const Napi::CallbackInfo& info,
  const std::vector<std::filesystem::path>& pluginLoadDirectories)
{
  auto fileName = NapiHelper::ExtractString(info[0], "fileName");

  if (!ValidateRelativePath(fileName)) {
    throw InvalidArgumentException("fileName", fileName);
  }

  for (const std::filesystem::path& dir : pluginLoadDirectories) {
    std::filesystem::path filePath = dir / (fileName + ".js");

    if (!std::filesystem::exists(filePath)) {
      continue; // Throws in the end of the function if nothing found
    }

    std::ifstream t(filePath);
    if (!t.is_open()) {
      throw std::runtime_error("Failed to open '" + filePath.string() +
                               "' for reading");
    }

    std::stringstream src;
    src << t.rdbuf();

    auto runScriptResult =
      JsEngine::GetSingleton()->RunScript(info.Env(), src.str(), fileName);
    auto exports =
      NapiHelper::ExtractObject(runScriptResult, "runScriptResult");

    if (auto& f = DevApi::nativeExportsMap[fileName]) {
      exports = f(exports);
    }

    return exports;
  }

  throw std::runtime_error("'" + fileName + "' doesn't exist");
}

Napi::Value DevApi::AddNativeExports(const Napi::CallbackInfo& info)
{
  auto fileName = NapiHelper::ExtractString(info[0], "fileName");
  auto exports = NapiHelper::ExtractObject(info[1], "exports");

  for (auto& [moduleName, f] : DevApi::nativeExportsMap) {
    if (moduleName == fileName ||
        std::filesystem::path(fileName).filename().string() == moduleName)
      exports = f(exports);
  }

  return exports;
}

namespace {
std::filesystem::path GetPluginPath(const std::string& pluginName,
                                    std::optional<std::string> folderOverride)
{
  if (!ValidateFilename(pluginName, /*allowDots*/ false)) {
    throw InvalidArgumentException("pluginName", pluginName);
  }

  // Folder override is alowed to be not in list of plugin folders
  // In this case it will be writable, but SkyrimPlatform will not monitor and
  // load plugins from it.
  if (folderOverride) {
    if (!ValidateFilename(folderOverride->data(), /*allowDots*/ false)) {
      throw InvalidArgumentException("folderOverride", *folderOverride);
    }

    return std::filesystem::path("Data/Platform") / *folderOverride /
      (pluginName + ".js");
  }

  auto pluginFolders = Settings::GetPlatformSettings()->GetPluginFolders();

  if (!pluginFolders) {
    throw NullPointerException("pluginFolders");
  }

  if (pluginFolders->empty()) {
    throw std::runtime_error("No plugin folders found");
  }

  auto folder = pluginFolders->front();

  return folder / (pluginName + ".js");
}
}

Napi::Value DevApi::GetPluginSourceCode(const Napi::CallbackInfo& info)
{
  // Multifile plugins unsupported
  auto pluginName = NapiHelper::ExtractString(info[0], "fileName");

  std::optional<std::string> overrideFolder;
  if (info.Length() >= 2) {
    auto overrideFolderCandidate = info[1];
    if (!overrideFolderCandidate.IsNull() &&
        !overrideFolderCandidate.IsUndefined()) {
      overrideFolder =
        NapiHelper::ExtractString(overrideFolderCandidate, "overrideFolder");
    }
  }

  return Napi::String::New(
    info.Env(),
    Viet::ReadFileIntoString(GetPluginPath(pluginName, overrideFolder)));
}

Napi::Value DevApi::WritePlugin(const Napi::CallbackInfo& info)
{
  // Multifile plugins unsupported
  auto pluginName = NapiHelper::ExtractString(info[0], "pluginName");
  auto newSources = NapiHelper::ExtractString(info[1], "newSources");

  std::optional<std::string> overrideFolder;
  if (info.Length() >= 3) {
    auto overrideFolderCandidate = info[2];
    if (!overrideFolderCandidate.IsNull() &&
        !overrideFolderCandidate.IsUndefined()) {
      overrideFolder =
        NapiHelper::ExtractString(overrideFolderCandidate, "overrideFolder");
    }
  }

  auto path = GetPluginPath(pluginName, overrideFolder);

  std::error_code err;
  CreateDirectoryRecursive(path.parent_path().string(), err);
  if (err) {
    throw std::runtime_error("Failed to create directory " +
                             path.parent_path().string() + ": " +
                             err.message());
  }

  std::ofstream f(path);
  f << newSources;
  f.close();
  if (!f) {
    throw std::runtime_error("Failed to write into " + path.string());
  }
  return info.Env().Undefined();
}

Napi::Value DevApi::GetPlatformVersion(const Napi::CallbackInfo& info)
{
  constexpr auto kSkyrimPlatformVersion = "2.9.0";
  return Napi::String::New(info.Env(), kSkyrimPlatformVersion);
}

Napi::Value DevApi::GetJsMemoryUsage(const Napi::CallbackInfo& info)
{
  return Napi::Number::New(info.Env(),
                           JsEngine::GetSingleton()->GetMemoryUsage());
}

Napi::Value DevApi::BlockPapyrusEvents(const Napi::CallbackInfo& info)
{
  bool block = NapiHelper::ExtractBoolean(info[0], "block");
  TESModPlatform::BlockPapyrusEvents(nullptr, -1, nullptr, block);
  return info.Env().Undefined();
}

namespace {
class WrapperScreenShotEventHandler : public RE::MenuEventHandler
{
public:
  WrapperScreenShotEventHandler(RE::MenuEventHandler* originalHandler_)
    : originalHandler(originalHandler_)
  {
  }

  bool CanProcess(RE::InputEvent* e) override
  {
    if (e->eventType == RE::INPUT_EVENT_TYPE::kButton) {
      if (strcmp(e->QUserEvent().c_str(), "Screenshot") == 0) {
        return originalHandler->CanProcess(e);
      }
    }

    return false;
  }
  bool ProcessKinect(RE::KinectEvent* e) override { return false; }
  bool ProcessThumbstick(RE::ThumbstickEvent* e) override { return false; }
  bool ProcessMouseMove(RE::MouseMoveEvent* e) override { return false; }
  bool ProcessButton(RE::ButtonEvent* e) override
  {
    if (strcmp(e->QUserEvent().c_str(), "Screenshot") == 0) {
      return originalHandler->ProcessButton(e);
    }

    return false;
  }

  RE::MenuEventHandler* originalHandler;
};
}

void DevApi::DisableCtrlPrtScnHotkey()
{
  auto mc = RE::MenuControls::GetSingleton();

  RE::MenuEventHandler* originalHandler =
    (RE::MenuEventHandler*)mc->screenshotHandler.get();
  RE::MenuEventHandler* handler =
    (RE::MenuEventHandler*)new WrapperScreenShotEventHandler(originalHandler);

  mc->RemoveHandler(originalHandler);
  mc->AddHandler(handler);
}

// -----------------------------------------------------------------------------
// FusPvP: favorites and hotkeys (1-8) of the player's items. SkyMP rebuilds the
// player's inventory from the server (connection, equipment refill...) and
// that drops this local data: the gamemode saves it with FuspvpGetFavorites and
// puts it back with FuspvpApplyFavorites. Hotkey -1 = favorite without a key.
// -----------------------------------------------------------------------------
namespace {
// An item's favorite / hotkey is an ExtraHotkey in one of its extra lists.
// Equipping / unequipping splits and merges these lists: an item could end up
// with several ExtraHotkey (one stale), and the game then refused to bind it.
std::vector<std::pair<RE::ExtraDataList*, RE::ExtraHotkey*>> FuspvpHotkeysOf(
  RE::InventoryEntryData* entry)
{
  std::vector<std::pair<RE::ExtraDataList*, RE::ExtraHotkey*>> out;
  if (!entry || !entry->extraLists) {
    return out;
  }
  for (auto* xList : *entry->extraLists) {
    if (auto* x = xList ? xList->GetByType<RE::ExtraHotkey>() : nullptr) {
      out.emplace_back(xList, x);
    }
  }
  return out;
}

int8_t FuspvpKeyOf(RE::ExtraHotkey* x)
{
  return static_cast<int8_t>(x->hotkey.underlying());
}

/** Bound key if any list has one, else -1 (favorite without key). */
int8_t FuspvpEntryKey(RE::InventoryEntryData* entry)
{
  int8_t key = -1;
  for (auto& [xList, x] : FuspvpHotkeysOf(entry)) {
    if (FuspvpKeyOf(x) >= 0) {
      key = FuspvpKeyOf(x);
    }
  }
  return key;
}
}

Napi::Value DevApi::FuspvpGetFavorites(const Napi::CallbackInfo& info)
{
  auto result = Napi::Array::New(info.Env());
  auto* player = RE::PlayerCharacter::GetSingleton();
  auto* changes = player ? player->GetInventoryChanges() : nullptr;
  if (!changes || !changes->entryList) {
    return result;
  }
  uint32_t i = 0;
  for (auto* entry : *changes->entryList) {
    if (!entry || !entry->GetObject() || FuspvpHotkeysOf(entry).empty()) {
      continue;
    }
    auto item = Napi::Array::New(info.Env(), 2);
    item.Set(0u, Napi::Number::New(info.Env(), entry->GetObject()->GetFormID()));
    item.Set(1u, Napi::Number::New(info.Env(), FuspvpEntryKey(entry)));
    result.Set(i++, item);
  }
  return result;
}

Napi::Value DevApi::FuspvpApplyFavorites(const Napi::CallbackInfo& info)
{
  int applied = 0;
  auto* player = RE::PlayerCharacter::GetSingleton();
  auto* changes = player ? player->GetInventoryChanges() : nullptr;
  if (!changes || !changes->entryList || !info[0].IsArray()) {
    return Napi::Number::New(info.Env(), applied);
  }
  auto list = info[0].As<Napi::Array>();
  for (uint32_t i = 0; i < list.Length(); ++i) {
    auto pair = list.Get(i).As<Napi::Array>();
    auto formId = pair.Get(0u).As<Napi::Number>().Uint32Value();
    auto key = static_cast<int8_t>(pair.Get(1u).As<Napi::Number>().Int32Value());
    RE::InventoryEntryData* target = nullptr;
    for (auto* entry : *changes->entryList) {
      if (entry && entry->GetObject() &&
          entry->GetObject()->GetFormID() == formId) {
        target = entry;
        break;
      }
    }
    if (!target) {
      continue; // not (yet) in the inventory
    }
    // A key is unique: another item holding it loses it (keeps its favorite).
    if (key >= 0) {
      for (auto* entry : *changes->entryList) {
        if (entry == target) {
          continue;
        }
        for (auto& [xList, x] : FuspvpHotkeysOf(entry)) {
          if (FuspvpKeyOf(x) == key) {
            x->hotkey = RE::ExtraHotkey::Hotkey::kUnbound;
          }
        }
      }
    }
    auto hotkeys = FuspvpHotkeysOf(target);
    if (hotkeys.empty()) {
      // The game's own "add to favorites": creates the extra data needed.
      RE::ExtraDataList* xList =
        target->extraLists && !target->extraLists->empty()
        ? target->extraLists->front()
        : nullptr;
      changes->SetFavorite(target, xList);
      hotkeys = FuspvpHotkeysOf(target);
    }
    if (hotkeys.empty()) {
      continue;
    }
    // Only one ExtraHotkey per item (stale duplicates removed).
    for (size_t k = 1; k < hotkeys.size(); ++k) {
      hotkeys[k].first->RemoveByType(RE::ExtraDataType::kHotkey);
    }
    if (hotkeys.size() > 1) {
      spdlog::info("FusPvP: {} duplicate hotkey(s) removed on {:x}",
                   hotkeys.size() - 1, formId);
    }
    hotkeys[0].second->hotkey = static_cast<RE::ExtraHotkey::Hotkey>(key);
    ++applied;
  }
  return Napi::Number::New(info.Env(), applied);
}

// -----------------------------------------------------------------------------
// FusPvP: the map only shows what is playable. The given map markers (points
// of interest) are shown as discovered; every other marker (cities, forbidden
// places...) is disabled, like Bethesda's markers hidden until a quest: not
// shown, never discovered, even when the player goes there. Called again
// regularly by the gamemode (a marker could be re-enabled).
// Returns the number of markers hidden.
// -----------------------------------------------------------------------------
Napi::Value DevApi::FuspvpApplyMapMarkers(const Napi::CallbackInfo& info)
{
  static std::vector<RE::FormID> markers; // all map markers, found once
  if (markers.empty()) {
    auto [forms, lock] = RE::TESForm::GetAllForms();
    RE::BSReadLockGuard guard(lock);
    for (auto& [id, form] : *forms) {
      auto* ref = form ? form->AsReference() : nullptr;
      if (ref && ref->extraList.HasType(RE::ExtraDataType::kMapMarker)) {
        markers.push_back(id);
      }
    }
    spdlog::info("FusPvP: {} map markers found", markers.size());
  }
  std::set<RE::FormID> shown;
  if (info[0].IsArray()) {
    auto list = info[0].As<Napi::Array>();
    for (uint32_t i = 0; i < list.Length(); ++i) {
      shown.insert(list.Get(i).As<Napi::Number>().Uint32Value());
    }
  }
  int hidden = 0;
  for (auto id : markers) {
    auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
    auto* x = ref ? ref->extraList.GetByType<RE::ExtraMapMarker>() : nullptr;
    if (!x || !x->mapData) {
      continue;
    }
    if (shown.contains(id)) {
      if (ref->IsDisabled()) {
        ref->Enable(false);
      }
      x->mapData->flags.set(RE::MapMarkerData::Flag::kVisible,
                            RE::MapMarkerData::Flag::kCanTravelTo);
    } else {
      x->mapData->flags.reset(RE::MapMarkerData::Flag::kVisible,
                              RE::MapMarkerData::Flag::kCanTravelTo);
      if (!ref->IsDisabled()) {
        ref->Disable();
      }
      ++hidden;
    }
  }
  return Napi::Number::New(info.Env(), hidden);
}

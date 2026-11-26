#pragma once

#include "NapiHelper.h"

namespace DevApi {
Napi::Value Require(
  const Napi::CallbackInfo& info,
  const std::vector<std::filesystem::path>& pluginLoadDirectories);
Napi::Value AddNativeExports(const Napi::CallbackInfo& info);

Napi::Value GetPluginSourceCode(const Napi::CallbackInfo& info);

Napi::Value WritePlugin(const Napi::CallbackInfo& info);

Napi::Value GetPlatformVersion(const Napi::CallbackInfo& info);

Napi::Value GetJsMemoryUsage(const Napi::CallbackInfo& info);

Napi::Value BlockPapyrusEvents(const Napi::CallbackInfo& info);

void DisableCtrlPrtScnHotkey();

// FusPvP: favorites and 1-8 keys of the player's items (see DevApi.cpp).
Napi::Value FuspvpGetFavorites(const Napi::CallbackInfo& info);
Napi::Value FuspvpApplyFavorites(const Napi::CallbackInfo& info);
// FusPvP: only the given map markers exist on the map (see DevApi.cpp).
Napi::Value FuspvpApplyMapMarkers(const Napi::CallbackInfo& info);

using NativeExportsMap =
  std::map<std::string, std::function<Napi::Object(const Napi::Object&)>>;

extern NativeExportsMap nativeExportsMap;

inline void Register(Napi::Env env, Napi::Object& exports,
                     NativeExportsMap nativeExportsMap,
                     const std::vector<std::filesystem::path>& builtScriptsDir)
{
  // Register may be called multiple times, so we merge maps
  for (auto& p : nativeExportsMap) {
    DevApi::nativeExportsMap.insert(p);
  }

  exports.Set(
    "require",
    Napi::Function::New(
      env,
      NapiHelper::WrapCppExceptions(
        [builtScriptsDir](const Napi::CallbackInfo& info) -> Napi::Value {
          return Require(info, builtScriptsDir);
        })));
  exports.Set(
    "addNativeExports",
    Napi::Function::New(env, NapiHelper::WrapCppExceptions(AddNativeExports)));
  exports.Set("getPluginSourceCode",
              Napi::Function::New(
                env, NapiHelper::WrapCppExceptions(GetPluginSourceCode)));
  exports.Set(
    "writePlugin",
    Napi::Function::New(env, NapiHelper::WrapCppExceptions(WritePlugin)));
  exports.Set("getPlatformVersion",
              Napi::Function::New(
                env, NapiHelper::WrapCppExceptions(GetPlatformVersion)));
  exports.Set(
    "getJsMemoryUsage",
    Napi::Function::New(env, NapiHelper::WrapCppExceptions(GetJsMemoryUsage)));
  exports.Set(
    "disableCtrlPrtScnHotkey",
    Napi::Function::New(env,
                        NapiHelper::WrapCppExceptions(
                          [](const Napi::CallbackInfo& info) -> Napi::Value {
                            DisableCtrlPrtScnHotkey();
                            return info.Env().Undefined();
                          })));
  exports.Set("fuspvpGetFavorites",
              Napi::Function::New(
                env, NapiHelper::WrapCppExceptions(FuspvpGetFavorites)));
  exports.Set("fuspvpApplyFavorites",
              Napi::Function::New(
                env, NapiHelper::WrapCppExceptions(FuspvpApplyFavorites)));
  exports.Set("fuspvpApplyMapMarkers",
              Napi::Function::New(
                env, NapiHelper::WrapCppExceptions(FuspvpApplyMapMarkers)));
  exports.Set("blockPapyrusEvents",
              Napi::Function::New(
                env, NapiHelper::WrapCppExceptions(BlockPapyrusEvents)));
}
}

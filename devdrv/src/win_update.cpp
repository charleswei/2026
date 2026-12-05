#include "devdrv/console.hpp"
#include "devdrv/platform.hpp"
#include "devdrv/text.hpp"
#include "win_text.hpp"

#include <objbase.h>
#include <oleauto.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace devdrv {
namespace {

const GUID kEmptyId = {};
const GUID kDispatchId = {0x00020400,
                          0x0000,
                          0x0000,
                          {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

struct Disp {
  IDispatch* pointer = nullptr;
  Disp() = default;
  explicit Disp(IDispatch* value) : pointer(value) {}
  ~Disp() { reset(); }
  Disp(const Disp&) = delete;
  Disp& operator=(const Disp&) = delete;
  Disp(Disp&& other) noexcept : pointer(other.pointer) { other.pointer = nullptr; }
  Disp& operator=(Disp&& other) noexcept {
    if (this != &other) {
      reset();
      pointer = other.pointer;
      other.pointer = nullptr;
    }
    return *this;
  }
  IDispatch* get() const { return pointer; }
  explicit operator bool() const { return pointer != nullptr; }
  void reset() {
    if (pointer != nullptr) {
      pointer->Release();
      pointer = nullptr;
    }
  }
};

struct ComInit {
  HRESULT hr = E_FAIL;
  ComInit() : hr(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
  ~ComInit() {
    if (hr == S_OK || hr == S_FALSE) {
      CoUninitialize();
    }
  }
  bool ok() const { return SUCCEEDED(hr); }
  ComInit(const ComInit&) = delete;
  ComInit& operator=(const ComInit&) = delete;
};

struct UpdateCache {
  ComInit com;
  Disp session;
  std::vector<Disp> updates;
};

std::unique_ptr<UpdateCache> g_cache;

struct ComCall {
  bool ok = false;
  HRESULT hr = E_FAIL;
  std::string error;
  VARIANT result;
  ComCall() { VariantInit(&result); }
  ~ComCall() { VariantClear(&result); }
  ComCall(const ComCall&) = delete;
  ComCall& operator=(const ComCall&) = delete;
  ComCall(ComCall&& other) noexcept
      : ok(other.ok), hr(other.hr), error(std::move(other.error)), result(other.result) {
    VariantInit(&other.result);
    other.ok = false;
  }
  ComCall& operator=(ComCall&&) = delete;
};

std::string HexHRESULT(HRESULT hr) {
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "0x%08lX",
                static_cast<unsigned long>(static_cast<unsigned>(hr)));
  return buffer;
}

std::string ExplainWu(HRESULT hr) {
  switch (static_cast<unsigned>(hr)) {
    case 0x80070422u:
      return "Windows Update 服务已禁用";
    case 0x8024001Eu:
      return "Windows Update 服务没有运行";
    case 0x8024002Eu:
      return "Windows Update 已被关闭";
    case 0x80240032u:
      return "搜索条件无效";
    case 0x80072EE2u:
      return "连接 Windows 更新超时";
    case 0x80072EE7u:
      return "找不到 Windows 更新服务器";
    case 0x80072EFDu:
      return "无法连接 Windows 更新";
    case 0x8024402Cu:
      return "无法解析 Windows 更新服务器";
    default:
      return {};
  }
}

void FreeException(EXCEPINFO& info) {
  if (info.bstrSource != nullptr) {
    SysFreeString(info.bstrSource);
  }
  if (info.bstrDescription != nullptr) {
    SysFreeString(info.bstrDescription);
  }
  if (info.bstrHelpFile != nullptr) {
    SysFreeString(info.bstrHelpFile);
  }
  info = {};
}

std::string DescribeComError(HRESULT hr, const EXCEPINFO& info) {
  std::string text = HexHRESULT(hr);
  const std::string known = ExplainWu(hr);
  if (!known.empty()) {
    text += " ";
    text += known;
  }
  if (info.bstrDescription != nullptr) {
    text += " ";
    text += WideToUtf8(info.bstrDescription);
  }
  return text;
}

ComCall Invoke(IDispatch* object, const wchar_t* name, WORD flags, VARIANT* args, UINT argCount) {
  ComCall call;
  if (object == nullptr) {
    call.error = "空的 COM 对象";
    return call;
  }
  DISPID id = 0;
  LPOLESTR names[1] = {const_cast<LPOLESTR>(name)};
  call.hr = object->GetIDsOfNames(kEmptyId, names, 1, LOCALE_USER_DEFAULT, &id);
  if (FAILED(call.hr)) {
    call.error = "找不到 " + WideToUtf8(name) + "（" + HexHRESULT(call.hr) + "）";
    return call;
  }

  std::vector<VARIANT> reversed;
  if (args != nullptr && argCount > 0) {
    reversed.assign(args, args + argCount);
    std::reverse(reversed.begin(), reversed.end());
  }
  DISPPARAMS params{};
  DISPID named = DISPID_PROPERTYPUT;
  if (!reversed.empty()) {
    params.rgvarg = reversed.data();
    params.cArgs = static_cast<UINT>(reversed.size());
  }
  if ((flags & DISPATCH_PROPERTYPUT) != 0) {
    params.cNamedArgs = 1;
    params.rgdispidNamedArgs = &named;
  }

  EXCEPINFO exception{};
  UINT argErr = 0;
  call.hr = object->Invoke(id, kEmptyId, LOCALE_USER_DEFAULT, flags, &params, &call.result,
                          &exception, &argErr);
  if (FAILED(call.hr)) {
    call.error = WideToUtf8(name) + " 失败：" + DescribeComError(call.hr, exception);
    FreeException(exception);
    return call;
  }
  FreeException(exception);
  call.ok = true;
  return call;
}

Disp AsDisp(VARIANT& value) {
  if (value.vt == VT_DISPATCH && value.pdispVal != nullptr) {
    value.pdispVal->AddRef();
    return Disp(value.pdispVal);
  }
  if (value.vt == (VT_DISPATCH | VT_BYREF) && value.ppdispVal != nullptr &&
      *value.ppdispVal != nullptr) {
    (*value.ppdispVal)->AddRef();
    return Disp(*value.ppdispVal);
  }
  return Disp();
}

std::string AsString(const VARIANT& value) {
  if (value.vt == VT_BSTR) {
    return value.bstrVal == nullptr ? std::string() : WideToUtf8(value.bstrVal);
  }
  if (value.vt == (VT_BSTR | VT_BYREF) && value.pbstrVal != nullptr &&
      *value.pbstrVal != nullptr) {
    return WideToUtf8(*value.pbstrVal);
  }
  if (value.vt == VT_EMPTY || value.vt == VT_NULL) {
    return {};
  }
  VARIANT converted;
  VariantInit(&converted);
  if (FAILED(VariantChangeType(&converted, const_cast<VARIANT*>(&value), 0, VT_BSTR)) ||
      converted.bstrVal == nullptr) {
    VariantClear(&converted);
    return {};
  }
  std::string text = WideToUtf8(converted.bstrVal);
  VariantClear(&converted);
  return text;
}

long AsLong(const VARIANT& value, bool& ok) {
  VARIANT converted;
  VariantInit(&converted);
  if (FAILED(VariantChangeType(&converted, const_cast<VARIANT*>(&value), 0, VT_I4))) {
    ok = false;
    return 0;
  }
  ok = true;
  const long number = converted.lVal;
  VariantClear(&converted);
  return number;
}

bool AsBool(const VARIANT& value, bool fallback) {
  VARIANT converted;
  VariantInit(&converted);
  if (FAILED(VariantChangeType(&converted, const_cast<VARIANT*>(&value), 0, VT_BOOL))) {
    return fallback;
  }
  const bool flag = converted.boolVal == VARIANT_TRUE;
  VariantClear(&converted);
  return flag;
}

std::string AsDate(const VARIANT& value) {
  VARIANT converted;
  VariantInit(&converted);
  if (FAILED(VariantChangeType(&converted, const_cast<VARIANT*>(&value), 0, VT_DATE))) {
    return {};
  }
  SYSTEMTIME time{};
  if (!VariantTimeToSystemTime(converted.date, &time) || time.wYear < 1980) {
    VariantClear(&converted);
    return {};
  }
  VariantClear(&converted);
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "%04u-%02u-%02u", time.wYear, time.wMonth, time.wDay);
  return buffer;
}

std::string GetString(IDispatch* object, const wchar_t* name) {
  ComCall call = Invoke(object, name, DISPATCH_PROPERTYGET, nullptr, 0);
  if (!call.ok) {
    return {};
  }
  return AsString(call.result);
}

std::string GetDate(IDispatch* object, const wchar_t* name) {
  ComCall call = Invoke(object, name, DISPATCH_PROPERTYGET, nullptr, 0);
  if (!call.ok) {
    return {};
  }
  return AsDate(call.result);
}

bool PutString(IDispatch* object, const wchar_t* name, const wchar_t* value, std::string& error) {
  VARIANT arg;
  VariantInit(&arg);
  arg.vt = VT_BSTR;
  arg.bstrVal = SysAllocString(value == nullptr ? L"" : value);
  if (arg.bstrVal == nullptr) {
    error = "内存不足";
    return false;
  }
  ComCall call = Invoke(object, name, DISPATCH_PROPERTYPUT, &arg, 1);
  VariantClear(&arg);
  if (!call.ok) {
    error = call.error;
    return false;
  }
  return true;
}

bool PutBool(IDispatch* object, const wchar_t* name, bool value, std::string& error) {
  VARIANT arg;
  VariantInit(&arg);
  arg.vt = VT_BOOL;
  arg.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
  ComCall call = Invoke(object, name, DISPATCH_PROPERTYPUT, &arg, 1);
  if (!call.ok) {
    error = call.error;
    return false;
  }
  return true;
}

bool PutDispatch(IDispatch* object, const wchar_t* name, IDispatch* value, std::string& error) {
  if (value == nullptr) {
    error = "空的 COM 对象";
    return false;
  }
  VARIANT arg;
  VariantInit(&arg);
  arg.vt = VT_DISPATCH;
  arg.pdispVal = value;
  value->AddRef();
  ComCall call = Invoke(object, name, DISPATCH_PROPERTYPUT, &arg, 1);
  VariantClear(&arg);
  if (!call.ok) {
    error = call.error;
    return false;
  }
  return true;
}

Disp CreateProg(const wchar_t* progId, std::string& error) {
  CLSID clsid{};
  const HRESULT lookup = CLSIDFromProgID(progId, &clsid);
  if (FAILED(lookup)) {
    error = "无法识别 " + WideToUtf8(progId) + "（" + HexHRESULT(lookup) + "）";
    return Disp();
  }
  IDispatch* created = nullptr;
  const HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, kDispatchId,
                                      reinterpret_cast<void**>(&created));
  if (FAILED(hr) || created == nullptr) {
    error = "无法创建 " + WideToUtf8(progId) + "（" + HexHRESULT(hr) + "）";
    return Disp();
  }
  return Disp(created);
}

Disp ItemAt(IDispatch* collection, long index, std::string& error) {
  VARIANT arg;
  VariantInit(&arg);
  arg.vt = VT_I4;
  arg.lVal = index;
  ComCall call = Invoke(collection, L"Item", DISPATCH_PROPERTYGET, &arg, 1);
  if (!call.ok) {
    ComCall retry = Invoke(collection, L"Item", DISPATCH_METHOD, &arg, 1);
    if (!retry.ok) {
      error = retry.error;
      return Disp();
    }
    Disp item = AsDisp(retry.result);
    if (!item) {
      error = "Windows 更新条目不是对象";
    }
    return item;
  }
  Disp item = AsDisp(call.result);
  if (!item) {
    error = "Windows 更新条目不是对象";
  }
  return item;
}

bool AddUpdate(IDispatch* collection, IDispatch* update, std::string& error) {
  if (update == nullptr) {
    error = "空的驱动对象";
    return false;
  }
  VARIANT arg;
  VariantInit(&arg);
  arg.vt = VT_DISPATCH;
  arg.pdispVal = update;
  update->AddRef();
  ComCall call = Invoke(collection, L"Add", DISPATCH_METHOD, &arg, 1);
  VariantClear(&arg);
  if (!call.ok) {
    error = call.error;
    return false;
  }
  return true;
}

bool ReadResultCode(IDispatch* object, long& code, std::string& error) {
  ComCall call = Invoke(object, L"ResultCode", DISPATCH_PROPERTYGET, nullptr, 0);
  if (!call.ok) {
    error = call.error;
    return false;
  }
  bool ok = false;
  code = AsLong(call.result, ok);
  if (!ok) {
    error = "无法读取操作结果";
    return false;
  }
  return true;
}

std::string ReadHresultText(IDispatch* object) {
  ComCall call = Invoke(object, L"HResult", DISPATCH_PROPERTYGET, nullptr, 0);
  if (!call.ok) {
    return {};
  }
  bool ok = false;
  const long value = AsLong(call.result, ok);
  if (!ok) {
    return {};
  }
  EXCEPINFO empty{};
  return DescribeComError(static_cast<HRESULT>(value), empty);
}

std::string ResultPhrase(long code) {
  switch (code) {
    case 2:
      return "安装成功";
    case 3:
      return "安装完成，但有部分错误";
    case 4:
      return "安装失败";
    case 5:
      return "安装被中止";
    default:
      return "安装没有完成（结果 " + std::to_string(code) + "）";
  }
}

}  // namespace

std::vector<UpdateCandidate> SearchOfficialUpdates(std::string& error) {
  error.clear();
  g_cache.reset();
  auto cache = std::make_unique<UpdateCache>();
  if (!cache->com.ok()) {
    error = cache->com.hr == RPC_E_CHANGED_MODE
                ? "COM 已经以不兼容的模式初始化，无法查询 Windows 更新"
                : "无法初始化 COM（" + HexHRESULT(cache->com.hr) + "）";
    return {};
  }

  std::string createError;
  cache->session = CreateProg(L"Microsoft.Update.Session", createError);
  if (!cache->session) {
    error = createError.empty() ? "无法创建 Windows 更新会话" : createError;
    return {};
  }
  PutString(cache->session.get(), L"ClientApplicationID", L"DevDrv", createError);

  ComCall searcherCall =
      Invoke(cache->session.get(), L"CreateUpdateSearcher", DISPATCH_METHOD, nullptr, 0);
  if (!searcherCall.ok) {
    error = searcherCall.error;
    return {};
  }
  Disp searcher = AsDisp(searcherCall.result);
  if (!searcher) {
    error = "Windows 更新没有返回搜索器";
    return {};
  }
  std::string ignored;
  PutBool(searcher.get(), L"Online", true, ignored);

  const wchar_t* criteria[] = {
      L"IsInstalled=0 and Type='Driver' and IsHidden=0",
      L"IsInstalled=0 and Type='Driver'",
  };
  Disp searchResult;
  std::string searchError;
  for (const wchar_t* criterion : criteria) {
    VARIANT arg;
    VariantInit(&arg);
    arg.vt = VT_BSTR;
    arg.bstrVal = SysAllocString(criterion);
    if (arg.bstrVal == nullptr) {
      searchError = "内存不足";
      continue;
    }
    ComCall found = Invoke(searcher.get(), L"Search", DISPATCH_METHOD, &arg, 1);
    VariantClear(&arg);
    if (!found.ok) {
      searchError = found.error;
      continue;
    }
    searchResult = AsDisp(found.result);
    if (!searchResult) {
      searchError = "Windows 更新没有返回搜索结果";
      continue;
    }
    searchError.clear();
    break;
  }
  if (!searchResult) {
    error = searchError.empty() ? "Windows 更新搜索失败" : searchError;
    return {};
  }

  long code = 0;
  std::string codeError;
  if (ReadResultCode(searchResult.get(), code, codeError) && code != 2 && code != 3) {
    error = "Windows 更新搜索未成功（结果 " + std::to_string(code) + "）";
    const std::string detail = ReadHresultText(searchResult.get());
    if (!detail.empty()) {
      error += "：" + detail;
    }
    return {};
  }

  ComCall updatesCall = Invoke(searchResult.get(), L"Updates", DISPATCH_PROPERTYGET, nullptr, 0);
  if (!updatesCall.ok) {
    error = updatesCall.error;
    return {};
  }
  Disp updates = AsDisp(updatesCall.result);
  if (!updates) {
    error = "Windows 更新没有返回驱动列表";
    return {};
  }
  ComCall countCall = Invoke(updates.get(), L"Count", DISPATCH_PROPERTYGET, nullptr, 0);
  if (!countCall.ok) {
    error = countCall.error;
    return {};
  }
  bool countOk = false;
  const long count = AsLong(countCall.result, countOk);
  if (!countOk || count < 0) {
    error = "无法读取 Windows 更新数量";
    return {};
  }

  std::vector<UpdateCandidate> candidates;
  for (long index = 0; index < count; ++index) {
    std::string itemError;
    Disp item = ItemAt(updates.get(), index, itemError);
    if (!item) {
      continue;
    }
    UpdateCandidate candidate;
    candidate.hardwareId = GetString(item.get(), L"DriverHardwareID");
    if (Trim(candidate.hardwareId).empty()) {
      continue;
    }
    candidate.title = GetString(item.get(), L"Title");
    candidate.publisher = GetString(item.get(), L"DriverProvider");
    candidate.manufacturer = GetString(item.get(), L"DriverManufacturer");
    candidate.model = GetString(item.get(), L"DriverModel");
    candidate.driverClass = GetString(item.get(), L"DriverClass");
    candidate.date = GetDate(item.get(), L"DriverVerDate");
    candidate.supportUrl = GetString(item.get(), L"SupportUrl");
    candidate.index = static_cast<int>(cache->updates.size());
    cache->updates.push_back(std::move(item));
    candidates.push_back(std::move(candidate));
  }

  g_cache = std::move(cache);
  return candidates;
}

bool InstallOfficialUpdates(const std::vector<int>& updateIndexes, std::string& message) {
  if (g_cache == nullptr || !g_cache->session) {
    message = "还没有 Windows 更新的搜索结果，无法安装。";
    return false;
  }

  std::vector<int> indexes;
  for (int index : updateIndexes) {
    if (std::find(indexes.begin(), indexes.end(), index) != indexes.end()) {
      continue;
    }
    if (index < 0 || static_cast<std::size_t>(index) >= g_cache->updates.size() ||
        !g_cache->updates[static_cast<std::size_t>(index)]) {
      message = "要安装的驱动索引无效。";
      return false;
    }
    indexes.push_back(index);
  }
  if (indexes.empty()) {
    message = "没有选择要安装的驱动。";
    return false;
  }

  std::string error;
  Disp collection = CreateProg(L"Microsoft.Update.UpdateColl", error);
  if (!collection) {
    message = error.empty() ? "无法创建 Windows 更新集合" : error;
    return false;
  }

  bool needDownload = false;
  for (int index : indexes) {
    IDispatch* update = g_cache->updates[static_cast<std::size_t>(index)].get();
    if (!AddUpdate(collection.get(), update, error)) {
      message = error;
      return false;
    }
    ComCall accepted = Invoke(update, L"EulaAccepted", DISPATCH_PROPERTYGET, nullptr, 0);
    if (accepted.ok && !AsBool(accepted.result, true)) {
      ComCall accept = Invoke(update, L"AcceptEula", DISPATCH_METHOD, nullptr, 0);
      if (!accept.ok) {
        message = "未能接受驱动许可协议：" + accept.error;
        return false;
      }
    }
    ComCall downloaded = Invoke(update, L"IsDownloaded", DISPATCH_PROPERTYGET, nullptr, 0);
    if (!downloaded.ok || !AsBool(downloaded.result, false)) {
      needDownload = true;
    }
  }

  if (needDownload) {
    ComCall downloaderCall =
        Invoke(g_cache->session.get(), L"CreateUpdateDownloader", DISPATCH_METHOD, nullptr, 0);
    if (!downloaderCall.ok) {
      message = downloaderCall.error;
      return false;
    }
    Disp downloader = AsDisp(downloaderCall.result);
    if (!downloader || !PutDispatch(downloader.get(), L"Updates", collection.get(), error)) {
      message = error.empty() ? "无法准备驱动下载" : error;
      return false;
    }
    WriteErr("正在从 Windows 更新下载驱动...\n");
    ComCall downloadCall = Invoke(downloader.get(), L"Download", DISPATCH_METHOD, nullptr, 0);
    if (!downloadCall.ok) {
      message = downloadCall.error;
      return false;
    }
    Disp downloadResult = AsDisp(downloadCall.result);
    long downloadCode = 2;
    if (downloadResult && ReadResultCode(downloadResult.get(), downloadCode, error) &&
        downloadCode != 2 && downloadCode != 3) {
      message = "驱动下载失败（结果 " + std::to_string(downloadCode) + "）";
      const std::string detail = ReadHresultText(downloadResult.get());
      if (!detail.empty()) {
        message += "：" + detail;
      }
      return false;
    }
  }

  ComCall installerCall =
      Invoke(g_cache->session.get(), L"CreateUpdateInstaller", DISPATCH_METHOD, nullptr, 0);
  if (!installerCall.ok) {
    message = installerCall.error;
    return false;
  }
  Disp installer = AsDisp(installerCall.result);
  if (!installer || !PutDispatch(installer.get(), L"Updates", collection.get(), error)) {
    message = error.empty() ? "无法准备驱动安装" : error;
    return false;
  }

  WriteErr("正在安装官方驱动...\n");
  ComCall installCall = Invoke(installer.get(), L"Install", DISPATCH_METHOD, nullptr, 0);
  if (!installCall.ok) {
    message = installCall.error;
    return false;
  }
  Disp installResult = AsDisp(installCall.result);
  if (!installResult) {
    message = "Windows 更新没有返回安装结果。";
    return false;
  }
  long installCode = 0;
  if (!ReadResultCode(installResult.get(), installCode, error)) {
    message = error;
    return false;
  }
  message = ResultPhrase(installCode) + "，共 " + std::to_string(indexes.size()) + " 个驱动";
  if (installCode != 2 && installCode != 3) {
    const std::string detail = ReadHresultText(installResult.get());
    if (!detail.empty()) {
      message += "：" + detail;
    }
    return false;
  }
  ComCall reboot = Invoke(installResult.get(), L"RebootRequired", DISPATCH_PROPERTYGET, nullptr, 0);
  if (reboot.ok && AsBool(reboot.result, false)) {
    message += "。需要重新启动电脑后驱动才会生效";
  }
  message += "。";
  return true;
}

}  // namespace devdrv

#include "devdrv/gui.hpp"

#include "devdrv/catalog.hpp"
#include "devdrv/suggest.hpp"
#include "win_internal.hpp"
#include "win_text.hpp"

#include <objbase.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <string>
#include <vector>

namespace devdrv {
namespace {

constexpr UINT kMsgBoot = WM_APP + 1;
constexpr UINT kMsgSearchDone = WM_APP + 2;
constexpr UINT kMsgInstallDone = WM_APP + 3;

enum Hit : int {
  kHitNone = 0,
  kHitClose = 1,
  kHitMin = 2,
  kHitInstall = 3,
  kHitDownload = 4,
  kHitLegacy = 5,
  kHitBack = 6,
  kHitSelectAll = 7,
  kHitCheckBase = 1000,
  kHitActionBase = 2000,
};

enum class JobType { Search, Install };

struct Job {
  JobType type = JobType::Search;
  std::vector<std::string> ids;
};

struct Shared {
  CRITICAL_SECTION lock;
  std::vector<Job> jobs;
  bool stop = false;
  ScanResult result;
  std::string message;
  bool installOk = false;
  int installedPackages = 0;
};

struct Chrome {
  RECT header{};
  RECT closeBtn{};
  RECT minBtn{};
  RECT monitor{};
  RECT installBtn{};
  RECT downloadBtn{};
  RECT legacyBtn{};
  RECT backBtn{};
  RECT selectBox{};
  RECT list{};
  int rowHeight = 74;
  int maxScroll = 0;
};

struct Window {
  HWND hwnd = nullptr;
  Shared shared{};
  HANDLE worker = nullptr;
  HANDLE wake = nullptr;
  ScanOptions options;
  Catalog catalog;
  int scroll = 0;
  int dpi = 96;
  int hover = kHitNone;
  bool selectAll = false;
  int queued = 0;
  int downloaded = 0;
  int finished = 0;
  bool busy = false;
  bool searched = false;
  std::string status;
  HFONT titleFont = nullptr;
  HFONT nameFont = nullptr;
  HFONT textFont = nullptr;
  HFONT smallFont = nullptr;
  HFONT buttonFont = nullptr;
};

int Scale(const Window* window, int px) {
  return MulDiv(px, window->dpi, 96);
}

HFONT MakeFont(int height, int weight) {
  return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                     OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                     DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
}

void RebuildFonts(Window* window) {
  if (window->titleFont != nullptr) DeleteObject(window->titleFont);
  if (window->nameFont != nullptr) DeleteObject(window->nameFont);
  if (window->textFont != nullptr) DeleteObject(window->textFont);
  if (window->smallFont != nullptr) DeleteObject(window->smallFont);
  if (window->buttonFont != nullptr) DeleteObject(window->buttonFont);
  window->titleFont = MakeFont(-Scale(window, 20), FW_SEMIBOLD);
  window->nameFont = MakeFont(-Scale(window, 16), FW_SEMIBOLD);
  window->textFont = MakeFont(-Scale(window, 15), FW_NORMAL);
  window->smallFont = MakeFont(-Scale(window, 13), FW_NORMAL);
  window->buttonFont = MakeFont(-Scale(window, 15), FW_NORMAL);
}

void DropFonts(Window* window) {
  if (window->titleFont != nullptr) DeleteObject(window->titleFont);
  if (window->nameFont != nullptr) DeleteObject(window->nameFont);
  if (window->textFont != nullptr) DeleteObject(window->textFont);
  if (window->smallFont != nullptr) DeleteObject(window->smallFont);
  if (window->buttonFont != nullptr) DeleteObject(window->buttonFont);
  window->titleFont = nullptr;
  window->nameFont = nullptr;
  window->textFont = nullptr;
  window->smallFont = nullptr;
  window->buttonFont = nullptr;
}

std::string RegString(HKEY root, const wchar_t* path, const wchar_t* valueName) {
  HKEY key = nullptr;
  if (RegOpenKeyExW(root, path, 0, KEY_READ, &key) != ERROR_SUCCESS) {
    return {};
  }
  DWORD type = 0;
  DWORD size = 0;
  if (RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &size) != ERROR_SUCCESS ||
      (type != REG_SZ && type != REG_EXPAND_SZ) || size < sizeof(wchar_t)) {
    RegCloseKey(key);
    return {};
  }
  std::wstring text(size / sizeof(wchar_t), L'\0');
  const LONG read = RegQueryValueExW(key, valueName, nullptr, &type,
                                     reinterpret_cast<LPBYTE>(text.data()), &size);
  RegCloseKey(key);
  if (read != ERROR_SUCCESS) {
    return {};
  }
  while (!text.empty() && text.back() == L'\0') {
    text.pop_back();
  }
  return WideToUtf8(text);
}

std::string MachineModel() {
  const std::string product =
      RegString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName");
  if (!product.empty()) {
    return product;
  }
  return "这台电脑";
}

std::string OperatingSystemText() {
  const wchar_t* path = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
  const std::string product = RegString(HKEY_LOCAL_MACHINE, path, L"ProductName");
  std::string release = RegString(HKEY_LOCAL_MACHINE, path, L"ReleaseId");
  if (release.empty()) {
    release = RegString(HKEY_LOCAL_MACHINE, path, L"DisplayVersion");
  }
  std::string base = "Windows";
  if (product.find("Windows 11") != std::string::npos) {
    base = "Windows 11";
  } else if (product.find("Windows 10") != std::string::npos) {
    base = "Windows 10";
  } else if (!product.empty()) {
    base = product;
  }
  SYSTEM_INFO info{};
  GetNativeSystemInfo(&info);
  if (info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ||
      info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) {
    base += " 64-bit";
  } else {
    base += " 32-bit";
  }
  if (!release.empty()) {
    base += "_";
    base += release;
  }
  return base;
}

void ApplyMachineIdentity(Window* window) {
  if (window->options.demo) {
    return;
  }
  window->catalog.model = MachineModel();
  window->catalog.operatingSystem = OperatingSystemText();
}

void PreserveChecks(Catalog& next, const Catalog& previous) {
  for (DriverPackage& package : next.packages) {
    for (const DriverPackage& old : previous.packages) {
      if (!package.instanceId.empty() && package.instanceId == old.instanceId) {
        package.checked = old.checked;
        break;
      }
    }
  }
}

Chrome MakeChrome(const Window* window, int width, int height) {
  Chrome chrome;
  const auto S = [&](int px) { return Scale(window, px); };
  chrome.header = RECT{0, 0, width, S(56)};
  const int margin = S(22);
  const int buttonH = S(38);
  const int buttonY = S(84);
  int right = width - margin;
  chrome.backBtn = RECT{right - S(84), buttonY, right, buttonY + buttonH};
  right = chrome.backBtn.left - S(10);
  chrome.legacyBtn = RECT{right - S(132), buttonY, right, buttonY + buttonH};
  right = chrome.legacyBtn.left - S(10);
  chrome.downloadBtn = RECT{right - S(148), buttonY, right, buttonY + buttonH};
  right = chrome.downloadBtn.left - S(10);
  chrome.installBtn = RECT{right - S(148), buttonY, right, buttonY + buttonH};
  chrome.closeBtn = RECT{width - S(48), S(12), width - S(12), S(48)};
  chrome.minBtn = RECT{width - S(88), S(12), width - S(52), S(48)};
  chrome.monitor = RECT{margin, S(70), margin + S(56), S(70) + S(48)};
  chrome.selectBox = RECT{margin + S(18), S(146), margin + S(36), S(164)};
  chrome.list = RECT{margin, S(188), width - margin, height - S(16)};
  chrome.rowHeight = S(76);
  const int content = static_cast<int>(window->catalog.packages.size()) * chrome.rowHeight;
  const int view = chrome.list.bottom - chrome.list.top;
  chrome.maxScroll = content > view ? content - view : 0;
  return chrome;
}

RECT RowRect(const Chrome& chrome, int index, int scroll) {
  const int top = chrome.list.top + index * chrome.rowHeight - scroll;
  return RECT{chrome.list.left, top, chrome.list.right, top + chrome.rowHeight};
}

bool ContainsPoint(const RECT& rect, int x, int y) {
  return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

void DrawUtf8(HDC dc, const std::string& text, RECT rect, UINT format, COLORREF color, HFONT font) {
  const std::wstring wide = Utf8ToWide(text);
  SetTextColor(dc, color);
  SetBkMode(dc, TRANSPARENT);
  HFONT old = static_cast<HFONT>(SelectObject(dc, font));
  DrawTextW(dc, wide.c_str(), static_cast<int>(wide.size()), &rect, format | DT_NOPREFIX);
  SelectObject(dc, old);
}

void FillRound(HDC dc, RECT rect, int radius, COLORREF fill, COLORREF border) {
  HBRUSH brush = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, border);
  HGDIOBJ oldBrush = SelectObject(dc, brush);
  HGDIOBJ oldPen = SelectObject(dc, pen);
  RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
  SelectObject(dc, oldBrush);
  SelectObject(dc, oldPen);
  DeleteObject(brush);
  DeleteObject(pen);
}

void DrawButton(HDC dc, RECT rect, const wchar_t* text, HFONT font, bool primary, bool hover,
                int radius) {
  const COLORREF fill = primary ? (hover ? RGB(36, 98, 230) : RGB(54, 120, 255)) : RGB(255, 255, 255);
  const COLORREF border = primary ? fill : (hover ? RGB(160, 174, 192) : RGB(196, 205, 214));
  FillRound(dc, rect, radius, fill, border);
  SetTextColor(dc, primary ? RGB(255, 255, 255) : RGB(55, 65, 81));
  SetBkMode(dc, TRANSPARENT);
  HFONT old = static_cast<HFONT>(SelectObject(dc, font));
  DrawTextW(dc, text, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(dc, old);
}

void DrawCheck(HDC dc, RECT rect, bool checked) {
  const COLORREF fill = checked ? RGB(54, 120, 255) : RGB(255, 255, 255);
  const COLORREF border = checked ? RGB(54, 120, 255) : RGB(190, 198, 208);
  FillRound(dc, rect, 4, fill, border);
  if (!checked) {
    return;
  }
  HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
  HGDIOBJ old = SelectObject(dc, pen);
  const int x = rect.left;
  const int y = rect.top;
  const int w = rect.right - rect.left;
  const int h = rect.bottom - rect.top;
  MoveToEx(dc, x + w / 5, y + h / 2, nullptr);
  LineTo(dc, x + w * 2 / 5, y + h * 7 / 10);
  LineTo(dc, x + w * 4 / 5, y + h / 3);
  SelectObject(dc, old);
  DeleteObject(pen);
}

void DrawGlyph(HDC dc, PackageIcon icon, int cx, int cy) {
  HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
  HGDIOBJ oldPen = SelectObject(dc, pen);
  HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
  switch (icon) {
    case PackageIcon::Display:
      Rectangle(dc, cx - 9, cy - 8, cx + 9, cy + 4);
      MoveToEx(dc, cx, cy + 4, nullptr);
      LineTo(dc, cx, cy + 8);
      MoveToEx(dc, cx - 6, cy + 8, nullptr);
      LineTo(dc, cx + 6, cy + 8);
      break;
    case PackageIcon::Audio:
      MoveToEx(dc, cx - 6, cy - 3, nullptr);
      LineTo(dc, cx - 6, cy + 3);
      LineTo(dc, cx - 2, cy + 3);
      LineTo(dc, cx + 4, cy + 8);
      LineTo(dc, cx + 4, cy - 8);
      LineTo(dc, cx - 2, cy - 3);
      LineTo(dc, cx - 6, cy - 3);
      Arc(dc, cx + 2, cy - 6, cx + 12, cy + 6, cx + 10, cy - 4, cx + 10, cy + 4);
      break;
    case PackageIcon::Network:
      Ellipse(dc, cx - 8, cy - 8, cx + 8, cy + 8);
      MoveToEx(dc, cx - 8, cy, nullptr);
      LineTo(dc, cx + 8, cy);
      Arc(dc, cx - 4, cy - 8, cx + 4, cy + 8, cx + 4, cy - 6, cx + 4, cy + 6);
      break;
    case PackageIcon::Power:
      MoveToEx(dc, cx - 6, cy - 8, nullptr);
      LineTo(dc, cx - 2, cy - 8);
      LineTo(dc, cx - 2, cy - 2);
      LineTo(dc, cx + 6, cy - 2);
      LineTo(dc, cx - 1, cy + 8);
      LineTo(dc, cx + 1, cy + 1);
      LineTo(dc, cx - 6, cy + 1);
      LineTo(dc, cx - 6, cy - 8);
      break;
    case PackageIcon::Chipset:
    case PackageIcon::Amt:
      RoundRect(dc, cx - 8, cy - 8, cx + 8, cy + 8, 3, 3);
      MoveToEx(dc, cx - 8, cy - 3, nullptr);
      LineTo(dc, cx - 12, cy - 3);
      MoveToEx(dc, cx - 8, cy + 3, nullptr);
      LineTo(dc, cx - 12, cy + 3);
      MoveToEx(dc, cx + 8, cy - 3, nullptr);
      LineTo(dc, cx + 12, cy - 3);
      MoveToEx(dc, cx + 8, cy + 3, nullptr);
      LineTo(dc, cx + 12, cy + 3);
      break;
    case PackageIcon::Bluetooth:
      MoveToEx(dc, cx - 4, cy - 7, nullptr);
      LineTo(dc, cx + 4, cy + 7);
      LineTo(dc, cx - 4, cy + 2);
      MoveToEx(dc, cx - 4, cy + 7, nullptr);
      LineTo(dc, cx + 4, cy - 7);
      LineTo(dc, cx - 4, cy - 2);
      MoveToEx(dc, cx, cy - 8, nullptr);
      LineTo(dc, cx, cy + 8);
      break;
    default:
      Ellipse(dc, cx - 7, cy - 7, cx + 7, cy + 7);
      MoveToEx(dc, cx - 3, cy, nullptr);
      LineTo(dc, cx + 4, cy);
      break;
  }
  SelectObject(dc, oldBrush);
  SelectObject(dc, oldPen);
  DeleteObject(pen);
}

void DrawMonitor(HDC dc, RECT rect) {
  HPEN pen = CreatePen(PS_SOLID, 2, RGB(96, 125, 155));
  HBRUSH fill = CreateSolidBrush(RGB(232, 242, 250));
  HGDIOBJ oldPen = SelectObject(dc, pen);
  HGDIOBJ oldBrush = SelectObject(dc, fill);
  RoundRect(dc, rect.left, rect.top, rect.right - 8, rect.bottom - 12, 6, 6);
  MoveToEx(dc, (rect.left + rect.right) / 2 - 8, rect.bottom - 12, nullptr);
  LineTo(dc, (rect.left + rect.right) / 2 - 8, rect.bottom - 4);
  MoveToEx(dc, rect.left + 8, rect.bottom - 4, nullptr);
  LineTo(dc, rect.right - 16, rect.bottom - 4);
  SelectObject(dc, oldBrush);
  SelectObject(dc, oldPen);
  DeleteObject(fill);
  DeleteObject(pen);
  HPEN bolt = CreatePen(PS_SOLID, 2, RGB(54, 120, 255));
  oldPen = SelectObject(dc, bolt);
  const int cx = (rect.left + rect.right - 8) / 2;
  const int cy = (rect.top + rect.bottom - 12) / 2;
  MoveToEx(dc, cx + 2, cy - 8, nullptr);
  LineTo(dc, cx - 4, cy + 1);
  LineTo(dc, cx + 1, cy + 1);
  LineTo(dc, cx - 2, cy + 8);
  LineTo(dc, cx + 5, cy - 1);
  LineTo(dc, cx, cy - 1);
  LineTo(dc, cx + 2, cy - 8);
  SelectObject(dc, oldPen);
  DeleteObject(bolt);
}

void PaintHeader(HDC dc, const Window* window, const Chrome& chrome, int width) {
  const int badge = Scale(window, 28);
  RECT badgeRect{Scale(window, 18), (chrome.header.bottom - badge) / 2,
                 Scale(window, 18) + badge, (chrome.header.bottom + badge) / 2};
  FillRound(dc, badgeRect, Scale(window, 6), RGB(54, 120, 255), RGB(54, 120, 255));
  DrawGlyph(dc, PackageIcon::Chipset, (badgeRect.left + badgeRect.right) / 2,
            (badgeRect.top + badgeRect.bottom) / 2);

  RECT title{badgeRect.right + Scale(window, 10), 0, width / 2 - Scale(window, 48),
             chrome.header.bottom};
  DrawUtf8(dc, "驱动安装工具", title, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(31, 41, 55),
           window->titleFont);
  RECT version{width / 2 - Scale(window, 80), 0, width / 2 + Scale(window, 80), chrome.header.bottom};
  DrawUtf8(dc, window->catalog.version, version, DT_CENTER | DT_VCENTER | DT_SINGLELINE,
           RGB(90, 104, 122), window->textFont);

  const bool minHover = window->hover == kHitMin;
  const bool closeHover = window->hover == kHitClose;
  if (minHover) {
    FillRound(dc, chrome.minBtn, 8, RGB(220, 232, 242), RGB(220, 232, 242));
  }
  if (closeHover) {
    FillRound(dc, chrome.closeBtn, 8, RGB(232, 84, 84), RGB(232, 84, 84));
  }
  SetBkMode(dc, TRANSPARENT);
  HFONT old = static_cast<HFONT>(SelectObject(dc, window->titleFont));
  SetTextColor(dc, RGB(90, 100, 112));
  DrawTextW(dc, L"—", -1, const_cast<RECT*>(&chrome.minBtn),
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  SetTextColor(dc, closeHover ? RGB(255, 255, 255) : RGB(90, 100, 112));
  DrawTextW(dc, L"×", -1, const_cast<RECT*>(&chrome.closeBtn),
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  SelectObject(dc, old);
}

void PaintRow(HDC dc, const Window* window, const Chrome& chrome, const DriverPackage& package,
              int index, int scroll) {
  RECT row = RowRect(chrome, index, scroll);
  if (row.bottom <= chrome.list.top || row.top >= chrome.list.bottom) {
    return;
  }
  RECT box = row;
  box.left += Scale(window, 16);
  box.right = box.left + Scale(window, 18);
  box.top += (chrome.rowHeight - Scale(window, 18)) / 2;
  box.bottom = box.top + Scale(window, 18);
  DrawCheck(dc, box, package.checked);

  const int iconSize = Scale(window, 40);
  RECT icon{box.right + Scale(window, 14), row.top + (chrome.rowHeight - iconSize) / 2,
            box.right + Scale(window, 14) + iconSize,
            row.top + (chrome.rowHeight - iconSize) / 2 + iconSize};
  FillRound(dc, icon, iconSize, RGB(54, 120, 255), RGB(54, 120, 255));
  DrawGlyph(dc, package.icon, (icon.left + icon.right) / 2, (icon.top + icon.bottom) / 2);

  const bool actionable = package.action != PackageAction::Installed;
  RECT action{row.right - Scale(window, 16) - Scale(window, 88),
              row.top + (chrome.rowHeight - Scale(window, 34)) / 2, row.right - Scale(window, 16),
              row.top + (chrome.rowHeight - Scale(window, 34)) / 2 + Scale(window, 34)};
  if (chrome.maxScroll > 0) {
    action.left -= Scale(window, 14);
    action.right -= Scale(window, 14);
  }
  if (actionable) {
    const bool hover = window->hover == kHitActionBase + index;
    DrawButton(dc, action, package.action == PackageAction::Install ? L"安装" : L"更新",
               window->buttonFont, true, hover, Scale(window, 8));
  } else {
    DrawUtf8(dc, "已安装", action, DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(156, 163, 175),
             window->textFont);
  }

  RECT nameLabel{icon.right + Scale(window, 12), row.top + Scale(window, 12), action.left - Scale(window, 8),
                 row.top + Scale(window, 36)};
  RECT nameValue = nameLabel;
  DrawUtf8(dc, "名称：", nameLabel, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(120, 130, 145),
           window->smallFont);
  nameValue.left += Scale(window, 48);
  DrawUtf8(dc, package.name, nameValue, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS,
           RGB(31, 41, 55), window->textFont);

  RECT meta{icon.right + Scale(window, 12), row.top + Scale(window, 38), action.left - Scale(window, 8),
            row.bottom - Scale(window, 10)};
  const std::string line = "类型：" + package.typeLabel + "      大小：" + package.sizeText +
                           "      版本：" + package.version;
  DrawUtf8(dc, line, meta, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, RGB(120, 130, 145),
           window->smallFont);

  HPEN linePen = CreatePen(PS_SOLID, 1, RGB(229, 233, 239));
  HGDIOBJ old = SelectObject(dc, linePen);
  MoveToEx(dc, chrome.list.left, row.bottom - 1, nullptr);
  LineTo(dc, chrome.list.right, row.bottom - 1);
  SelectObject(dc, old);
  DeleteObject(linePen);
}

void PaintScroll(HDC dc, const Chrome& chrome, int scroll) {
  if (chrome.maxScroll <= 0) {
    return;
  }
  const int track = chrome.list.bottom - chrome.list.top;
  const int content = track + chrome.maxScroll;
  int thumb = track * track / content;
  if (thumb < 28) {
    thumb = 28;
  }
  const int travel = track - thumb;
  const int top = chrome.list.top + (travel * scroll / chrome.maxScroll);
  RECT bar{chrome.list.right - 10, top, chrome.list.right - 4, top + thumb};
  FillRound(dc, bar, 6, RGB(196, 208, 220), RGB(196, 208, 220));
}

void PaintWindow(Window* window, HDC dc, int width, int height) {
  const Chrome chrome = MakeChrome(window, width, height);
  TRIVERTEX vertex[2];
  vertex[0] = {0, 0, static_cast<COLOR16>(132 << 8), static_cast<COLOR16>(190 << 8),
               static_cast<COLOR16>(229 << 8), 0};
  vertex[1] = {width, chrome.list.top, static_cast<COLOR16>(234 << 8), static_cast<COLOR16>(244 << 8),
               static_cast<COLOR16>(251 << 8), 0};
  GRADIENT_RECT mesh{0, 1};
  GradientFill(dc, vertex, 2, &mesh, 1, GRADIENT_FILL_RECT_V);
  RECT below{0, chrome.list.top, width, height};
  HBRUSH pageBrush = CreateSolidBrush(RGB(234, 244, 251));
  FillRect(dc, &below, pageBrush);
  DeleteObject(pageBrush);
  PaintHeader(dc, window, chrome, width);
  DrawMonitor(dc, chrome.monitor);

  RECT model{chrome.monitor.right + Scale(window, 8), chrome.monitor.top - Scale(window, 2),
             chrome.installBtn.left - Scale(window, 12), chrome.monitor.top + Scale(window, 24)};
  DrawUtf8(dc, window->catalog.model, model, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS,
           RGB(31, 41, 55), window->nameFont);
  RECT os = model;
  os.top = model.bottom;
  os.bottom = chrome.monitor.bottom + Scale(window, 4);
  DrawUtf8(dc, window->catalog.operatingSystem, os, DT_LEFT | DT_TOP | DT_SINGLELINE, RGB(120, 130, 145),
           window->smallFont);

  const int radius = Scale(window, 8);
  DrawButton(dc, chrome.installBtn, L"安装选中驱动", window->buttonFont, true,
             window->hover == kHitInstall, radius);
  DrawButton(dc, chrome.downloadBtn, L"官网驱动下载", window->buttonFont, true,
             window->hover == kHitDownload, radius);
  DrawButton(dc, chrome.legacyBtn, L"旧版查询", window->buttonFont, true, window->hover == kHitLegacy,
             radius);
  DrawButton(dc, chrome.backBtn, L"返回", window->buttonFont, false, window->hover == kHitBack, radius);

  DrawCheck(dc, chrome.selectBox, window->selectAll);
  RECT selectLabel{chrome.selectBox.right + Scale(window, 8), chrome.selectBox.top - Scale(window, 4),
                   chrome.selectBox.right + Scale(window, 64), chrome.selectBox.bottom + Scale(window, 4)};
  DrawUtf8(dc, "全选", selectLabel, DT_LEFT | DT_VCENTER | DT_SINGLELINE, RGB(55, 65, 81),
           window->textFont);

  std::string counters = "共下载 " + std::to_string(window->queued) + " 个驱动，下载完成 " +
                         std::to_string(window->downloaded) + " 个驱动，安装完成 " +
                         std::to_string(window->finished) + " 个驱动";
  if (!window->status.empty()) {
    counters += "      " + window->status;
  }
  RECT counterRect{selectLabel.right + Scale(window, 8), selectLabel.top, chrome.list.right,
                   selectLabel.bottom};
  DrawUtf8(dc, counters, counterRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS,
           RGB(71, 85, 105), window->smallFont);

  HBRUSH listBrush = CreateSolidBrush(RGB(255, 255, 255));
  FillRect(dc, &chrome.list, listBrush);
  DeleteObject(listBrush);
  HPEN border = CreatePen(PS_SOLID, 1, RGB(226, 232, 240));
  HGDIOBJ oldPen = SelectObject(dc, border);
  HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
  Rectangle(dc, chrome.list.left, chrome.list.top, chrome.list.right, chrome.list.bottom);
  SelectObject(dc, oldBrush);
  SelectObject(dc, oldPen);
  DeleteObject(border);

  const int saved = SaveDC(dc);
  IntersectClipRect(dc, chrome.list.left + 1, chrome.list.top + 1, chrome.list.right - 1,
                    chrome.list.bottom - 1);
  if (window->catalog.packages.empty()) {
    RECT empty = chrome.list;
    DrawUtf8(dc, window->status.empty() ? "没有可显示的驱动" : window->status, empty,
             DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(120, 130, 145), window->textFont);
  } else {
    for (int index = 0; index < static_cast<int>(window->catalog.packages.size()); ++index) {
      PaintRow(dc, window, chrome, window->catalog.packages[static_cast<std::size_t>(index)], index,
               window->scroll);
    }
  }
  RestoreDC(dc, saved);
  PaintScroll(dc, chrome, window->scroll);

  HPEN frame = CreatePen(PS_SOLID, 1, RGB(186, 208, 224));
  oldPen = SelectObject(dc, frame);
  oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
  Rectangle(dc, 0, 0, width, height);
  SelectObject(dc, oldBrush);
  SelectObject(dc, oldPen);
  DeleteObject(frame);
}

int HitTest(const Window* window, int x, int y, const Chrome& chrome) {
  if (ContainsPoint(chrome.closeBtn, x, y)) return kHitClose;
  if (ContainsPoint(chrome.minBtn, x, y)) return kHitMin;
  if (ContainsPoint(chrome.installBtn, x, y)) return kHitInstall;
  if (ContainsPoint(chrome.downloadBtn, x, y)) return kHitDownload;
  if (ContainsPoint(chrome.legacyBtn, x, y)) return kHitLegacy;
  if (ContainsPoint(chrome.backBtn, x, y)) return kHitBack;
  RECT selectHit = chrome.selectBox;
  InflateRect(&selectHit, Scale(window, 28), Scale(window, 6));
  if (ContainsPoint(selectHit, x, y)) return kHitSelectAll;
  if (!ContainsPoint(chrome.list, x, y)) return kHitNone;
  for (int index = 0; index < static_cast<int>(window->catalog.packages.size()); ++index) {
    RECT row = RowRect(chrome, index, window->scroll);
    if (!ContainsPoint(row, x, y)) {
      continue;
    }
    RECT box{row.left + Scale(window, 10), row.top, row.left + Scale(window, 44), row.bottom};
    if (ContainsPoint(box, x, y)) return kHitCheckBase + index;
    if (window->catalog.packages[static_cast<std::size_t>(index)].action != PackageAction::Installed) {
      RECT action{row.right - Scale(window, 120), row.top, row.right - Scale(window, 8), row.bottom};
      if (ContainsPoint(action, x, y)) return kHitActionBase + index;
    }
    return kHitCheckBase + index;
  }
  return kHitNone;
}

void SyncSelectAll(Window* window) {
  window->selectAll = !window->catalog.packages.empty();
  for (const DriverPackage& package : window->catalog.packages) {
    if (!package.checked) {
      window->selectAll = false;
      break;
    }
  }
}

void SetAllChecked(Window* window, bool checked) {
  window->selectAll = checked;
  for (DriverPackage& package : window->catalog.packages) {
    package.checked = checked;
  }
}

void OpenUrl(const std::string& url) {
  if (url.empty()) {
    return;
  }
  const std::wstring wide = Utf8ToWide(url);
  ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenCheckedUrls(const Catalog& catalog) {
  std::vector<std::string> urls;
  for (const DriverPackage& package : catalog.packages) {
    if (!package.checked || package.url.empty()) {
      continue;
    }
    if (std::find(urls.begin(), urls.end(), package.url) == urls.end()) {
      urls.push_back(package.url);
    }
  }
  int opened = 0;
  for (const std::string& url : urls) {
    OpenUrl(url);
    if (++opened >= 3) {
      break;
    }
  }
}

void Enqueue(Window* window, Job job) {
  EnterCriticalSection(&window->shared.lock);
  window->shared.jobs.push_back(std::move(job));
  LeaveCriticalSection(&window->shared.lock);
  SetEvent(window->wake);
}

void MessageBoxUtf8(HWND hwnd, const std::string& text, const wchar_t* title, UINT type) {
  const std::wstring wide = Utf8ToWide(text);
  MessageBoxW(hwnd, wide.c_str(), title, type);
}

std::vector<std::string> CheckedIds(const Catalog& catalog) {
  std::vector<std::string> ids;
  for (const DriverPackage& package : catalog.packages) {
    if (package.checked && !package.instanceId.empty()) {
      ids.push_back(package.instanceId);
    }
  }
  return ids;
}

bool AnyChecked(const Catalog& catalog) {
  for (const DriverPackage& package : catalog.packages) {
    if (package.checked) {
      return true;
    }
  }
  return false;
}

void DoSearch(Window* window, bool keepBusy) {
  std::string error;
  const std::vector<UpdateCandidate> updates = SearchOfficialUpdates(error);
  EnterCriticalSection(&window->shared.lock);
  window->shared.result.updates = updates;
  window->shared.result.windowsUpdateQueried = error.empty();
  window->shared.result.warning = error;
  window->shared.message = error.empty() ? "Windows 更新搜索完成" : error;
  LeaveCriticalSection(&window->shared.lock);
  PostMessageW(window->hwnd, kMsgSearchDone, keepBusy ? 1 : 0, 0);
}

void DoInstall(Window* window, const std::vector<std::string>& ids) {
  EnterCriticalSection(&window->shared.lock);
  const bool queried = window->shared.result.windowsUpdateQueried;
  LeaveCriticalSection(&window->shared.lock);
  if (!queried && window->options.searchOnline) {
    DoSearch(window, true);
  }

  ScanResult snapshot;
  EnterCriticalSection(&window->shared.lock);
  snapshot = window->shared.result;
  LeaveCriticalSection(&window->shared.lock);

  std::vector<int> indexes;
  for (const DeviceRecord& device : snapshot.devices) {
    if (std::find(ids.begin(), ids.end(), device.instanceId) == ids.end()) {
      continue;
    }
    const std::vector<DriverSuggestion> suggestions =
        SuggestOfficialDrivers(device, snapshot.updates, snapshot.windowsUpdateQueried);
    for (const DriverSuggestion& suggestion : suggestions) {
      if (!suggestion.canInstall || suggestion.updateIndex < 0) {
        continue;
      }
      if (std::find(indexes.begin(), indexes.end(), suggestion.updateIndex) == indexes.end()) {
        indexes.push_back(suggestion.updateIndex);
      }
    }
  }

  std::string message;
  bool ok = false;
  if (indexes.empty()) {
    message = "选中的驱动不能通过 Windows 更新自动安装。请用“官网驱动下载”打开厂商页面，按硬件 ID 手动安装。";
  } else if (!IsRunningElevated()) {
    message = "安装驱动需要管理员权限。请关闭窗口，右键程序，选择“以管理员身份运行”。";
  } else {
    ok = InstallOfficialUpdates(indexes, message);
  }
  EnterCriticalSection(&window->shared.lock);
  window->shared.message = message;
  window->shared.installOk = ok;
  window->shared.installedPackages = ok ? static_cast<int>(indexes.size()) : 0;
  LeaveCriticalSection(&window->shared.lock);
  PostMessageW(window->hwnd, kMsgInstallDone, 0, 0);
}

DWORD WINAPI WorkerMain(LPVOID param) {
  auto* window = static_cast<Window*>(param);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  for (;;) {
    WaitForSingleObject(window->wake, INFINITE);
    std::vector<Job> jobs;
    bool stop = false;
    EnterCriticalSection(&window->shared.lock);
    jobs.swap(window->shared.jobs);
    stop = window->shared.stop && jobs.empty();
    LeaveCriticalSection(&window->shared.lock);
    if (stop) {
      break;
    }
    for (const Job& job : jobs) {
      if (job.type == JobType::Search) {
        DoSearch(window, false);
      } else {
        DoInstall(window, job.ids);
      }
    }
    EnterCriticalSection(&window->shared.lock);
    stop = window->shared.stop && window->shared.jobs.empty();
    LeaveCriticalSection(&window->shared.lock);
    if (stop) {
      break;
    }
  }
  CoUninitialize();
  return 0;
}

void StartInstall(Window* window, const std::vector<std::string>& ids) {
  if (window->options.demo || !window->shared.result.live) {
    MessageBoxUtf8(window->hwnd, "演示模式不会安装驱动。勾选后可以用“官网驱动下载”打开官方页面。",
                   L"驱动安装工具", MB_OK | MB_ICONINFORMATION);
    return;
  }
  if (window->busy) {
    return;
  }
  if (!IsRunningElevated()) {
    MessageBoxUtf8(window->hwnd, "安装驱动需要管理员权限。请右键程序，选择“以管理员身份运行”。",
                   L"驱动安装工具", MB_OK | MB_ICONWARNING);
    return;
  }
  const int answer = MessageBoxW(
      window->hwnd, L"将通过 Windows 更新安装选中的官方驱动。\n继续即表示接受这些驱动的许可协议。",
      L"安装选中驱动", MB_OKCANCEL | MB_ICONQUESTION);
  if (answer != IDOK) {
    return;
  }
  window->busy = true;
  window->queued = static_cast<int>(ids.size());
  window->status = "正在安装官方驱动…";
  Job job;
  job.type = JobType::Install;
  job.ids = ids;
  Enqueue(window, std::move(job));
  InvalidateRect(window->hwnd, nullptr, FALSE);
}

void OnCommand(Window* window, int hit) {
  if (hit == kHitClose || hit == kHitBack) {
    DestroyWindow(window->hwnd);
    return;
  }
  if (hit == kHitMin) {
    ShowWindow(window->hwnd, SW_MINIMIZE);
    return;
  }
  if (hit == kHitSelectAll) {
    SetAllChecked(window, !window->selectAll);
    InvalidateRect(window->hwnd, nullptr, FALSE);
    return;
  }
  if (hit >= kHitCheckBase && hit < kHitActionBase) {
    const int index = hit - kHitCheckBase;
    if (index >= 0 && index < static_cast<int>(window->catalog.packages.size())) {
      DriverPackage& package = window->catalog.packages[static_cast<std::size_t>(index)];
      package.checked = !package.checked;
      SyncSelectAll(window);
      InvalidateRect(window->hwnd, nullptr, FALSE);
    }
    return;
  }
  if (hit >= kHitActionBase) {
    const int index = hit - kHitActionBase;
    if (index >= 0 && index < static_cast<int>(window->catalog.packages.size())) {
      DriverPackage& package = window->catalog.packages[static_cast<std::size_t>(index)];
      package.checked = true;
      SyncSelectAll(window);
      StartInstall(window, {package.instanceId});
    }
    return;
  }
  if (hit == kHitInstall) {
    const std::vector<std::string> ids = CheckedIds(window->catalog);
    if (ids.empty()) {
      MessageBoxUtf8(window->hwnd, "请先勾选要安装的驱动。", L"驱动安装工具", MB_OK | MB_ICONINFORMATION);
      return;
    }
    StartInstall(window, ids);
    return;
  }
  if (hit == kHitDownload || hit == kHitLegacy) {
    if (!AnyChecked(window->catalog)) {
      MessageBoxUtf8(window->hwnd, "请先勾选驱动，再打开对应的厂商官网。", L"驱动安装工具",
                     MB_OK | MB_ICONINFORMATION);
      return;
    }
    if (hit == kHitLegacy) {
      MessageBoxUtf8(window->hwnd,
                     "旧版本驱动请到芯片厂商或计算机制造商的官网，按硬件 ID 查询后手动下载。接下来会打开已勾选驱动的官方页面。",
                     L"旧版查询", MB_OK | MB_ICONINFORMATION);
    }
    OpenCheckedUrls(window->catalog);
  }
}

void ClampScroll(Window* window) {
  RECT client{};
  GetClientRect(window->hwnd, &client);
  const Chrome chrome = MakeChrome(window, client.right, client.bottom);
  if (window->scroll < 0) window->scroll = 0;
  if (window->scroll > chrome.maxScroll) window->scroll = chrome.maxScroll;
}

void RefreshRound(Window* window) {
  RECT client{};
  GetClientRect(window->hwnd, &client);
  HRGN region = CreateRoundRectRgn(0, 0, client.right + 1, client.bottom + 1, Scale(window, 16),
                                   Scale(window, 16));
  SetWindowRgn(window->hwnd, region, TRUE);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  Window* window = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (message == WM_CREATE) {
    auto* created = reinterpret_cast<CREATESTRUCTW*>(lparam);
    window = static_cast<Window*>(created->lpCreateParams);
    window->hwnd = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
    HDC screen = GetDC(nullptr);
    const int dpi = screen == nullptr ? 96 : GetDeviceCaps(screen, LOGPIXELSX);
    if (screen != nullptr) {
      ReleaseDC(nullptr, screen);
    }
    window->dpi = dpi > 0 ? dpi : 96;
    RebuildFonts(window);
    RefreshRound(window);
    return 0;
  }
  if (window == nullptr) {
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  switch (message) {
    case WM_ERASEBKGND:
      return 1;
    case WM_SIZE:
      ClampScroll(window);
      RefreshRound(window);
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case kMsgBoot: {
      if (window->options.demo) {
        window->catalog = MakeDemoCatalog();
        window->status.clear();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      window->status = "正在读取设备管理器…";
      InvalidateRect(hwnd, nullptr, FALSE);
      UpdateWindow(hwnd);
      ScanOptions scan = window->options;
      scan.searchOnline = false;
      scan.demo = false;
      std::string fatal;
      window->shared.result = ScanMachine(scan, fatal);
      if (!fatal.empty()) {
        MessageBoxUtf8(hwnd, fatal, L"驱动安装工具", MB_OK | MB_ICONERROR);
        DestroyWindow(hwnd);
        return 0;
      }
      window->catalog = BuildCatalog(window->shared.result);
      ApplyMachineIdentity(window);
      window->status.clear();
      if (window->options.searchOnline) {
        window->busy = true;
        window->status = "正在通过 Windows 更新搜索官方驱动…";
        Job job;
        job.type = JobType::Search;
        Enqueue(window, std::move(job));
      }
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case kMsgSearchDone: {
      Catalog rebuilt;
      std::string warning;
      EnterCriticalSection(&window->shared.lock);
      rebuilt = BuildCatalog(window->shared.result);
      warning = window->shared.result.warning;
      LeaveCriticalSection(&window->shared.lock);
      PreserveChecks(rebuilt, window->catalog);
      window->catalog = std::move(rebuilt);
      ApplyMachineIdentity(window);
      window->searched = true;
      if (wparam == 0) {
        window->busy = false;
        window->status = warning.empty() ? std::string() : "Windows 更新没有查完";
      }
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case kMsgInstallDone: {
      std::string message;
      bool ok = false;
      int count = 0;
      EnterCriticalSection(&window->shared.lock);
      message = window->shared.message;
      ok = window->shared.installOk;
      count = window->shared.installedPackages;
      LeaveCriticalSection(&window->shared.lock);
      window->busy = false;
      window->status.clear();
      if (ok) {
        window->downloaded = count;
        window->finished = count;
      }
      if (!message.empty()) {
        MessageBoxUtf8(hwnd, message, L"驱动安装工具", ok ? MB_ICONINFORMATION : MB_ICONWARNING);
      }
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_MOUSEMOVE: {
      RECT client{};
      GetClientRect(hwnd, &client);
      const Chrome chrome = MakeChrome(window, client.right, client.bottom);
      const int hit = HitTest(window, GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam), chrome);
      if (hit != window->hover) {
        window->hover = hit;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_SETCURSOR: {
      if (LOWORD(lparam) == HTCLIENT && window->hover != kHitNone) {
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_HAND)));
        return TRUE;
      }
      break;
    }
    case WM_LBUTTONDOWN: {
      RECT client{};
      GetClientRect(hwnd, &client);
      const Chrome chrome = MakeChrome(window, client.right, client.bottom);
      const int x = GET_X_LPARAM(lparam);
      const int y = GET_Y_LPARAM(lparam);
      const int hit = HitTest(window, x, y, chrome);
      if (hit == kHitNone && y < chrome.header.bottom) {
        ReleaseCapture();
        SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return 0;
      }
      OnCommand(window, hit);
      return 0;
    }
    case WM_MOUSEWHEEL: {
      const int delta = GET_WHEEL_DELTA_WPARAM(wparam);
      window->scroll -= (delta / WHEEL_DELTA) * Scale(window, 76);
      ClampScroll(window);
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_KEYDOWN:
      if (wparam == VK_ESCAPE) {
        DestroyWindow(hwnd);
        return 0;
      }
      break;
    case WM_PAINT: {
      PAINTSTRUCT paint{};
      HDC dc = BeginPaint(hwnd, &paint);
      RECT client{};
      GetClientRect(hwnd, &client);
      HDC memory = CreateCompatibleDC(dc);
      HBITMAP bitmap = CreateCompatibleBitmap(dc, client.right, client.bottom);
      HGDIOBJ old = SelectObject(memory, bitmap);
      PaintWindow(window, memory, client.right, client.bottom);
      BitBlt(dc, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
      SelectObject(memory, old);
      DeleteObject(bitmap);
      DeleteDC(memory);
      EndPaint(hwnd, &paint);
      return 0;
    }
    case WM_DESTROY:
      EnterCriticalSection(&window->shared.lock);
      window->shared.stop = true;
      LeaveCriticalSection(&window->shared.lock);
      if (window->wake != nullptr) {
        SetEvent(window->wake);
      }
      if (window->worker != nullptr) {
        WaitForSingleObject(window->worker, INFINITE);
        CloseHandle(window->worker);
        window->worker = nullptr;
      }
      DropFonts(window);
      PostQuitMessage(0);
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

void HideSoleConsole() {
  DWORD ids[8] = {};
  const DWORD count = GetConsoleProcessList(ids, 8);
  if (count == 1) {
    HWND console = GetConsoleWindow();
    if (console != nullptr) {
      ShowWindow(console, SW_HIDE);
    }
  }
}

}  // namespace

int RunDriverWindow(const ScanOptions& options) {
  HideSoleConsole();
  auto* window = new Window();
  window->options = options;
  if (options.demo) {
    window->catalog = MakeDemoCatalog();
  } else {
    window->catalog.model = "正在读取…";
    window->catalog.operatingSystem = "";
    window->catalog.version = "1.0.0";
  }
  InitializeCriticalSection(&window->shared.lock);
  window->wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!options.demo) {
    window->worker = CreateThread(nullptr, 0, WorkerMain, window, 0, nullptr);
  }

  WNDCLASSW klass{};
  klass.lpfnWndProc = WindowProc;
  klass.hInstance = GetModuleHandleW(nullptr);
  klass.lpszClassName = L"DevDrvWindow";
  klass.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
  klass.hIcon = LoadIconW(nullptr, reinterpret_cast<LPCWSTR>(IDI_APPLICATION));
  RegisterClassW(&klass);

  const int width = 1100;
  const int height = 700;
  const int x = std::max(0, (GetSystemMetrics(SM_CXSCREEN) - width) / 2);
  const int y = std::max(0, (GetSystemMetrics(SM_CYSCREEN) - height) / 2);
  HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, klass.lpszClassName, L"驱动安装工具", WS_POPUP | WS_VISIBLE,
                              x, y, width, height, nullptr, nullptr, klass.hInstance, window);
  if (hwnd == nullptr) {
    EnterCriticalSection(&window->shared.lock);
    window->shared.stop = true;
    LeaveCriticalSection(&window->shared.lock);
    if (window->wake != nullptr) {
      SetEvent(window->wake);
    }
    if (window->worker != nullptr) {
      WaitForSingleObject(window->worker, INFINITE);
      CloseHandle(window->worker);
    }
    DeleteCriticalSection(&window->shared.lock);
    if (window->wake != nullptr) CloseHandle(window->wake);
    delete window;
    return 1;
  }
  PostMessageW(hwnd, kMsgBoot, 0, 0);

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  if (window->wake != nullptr) {
    CloseHandle(window->wake);
  }
  DeleteCriticalSection(&window->shared.lock);
  delete window;
  return 0;
}

}  // namespace devdrv

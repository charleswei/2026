#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "present.h"
#include "smbios.h"

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr COLORREF kBg = RGB(241, 245, 249);
constexpr COLORREF kCard = RGB(255, 255, 255);
constexpr COLORREF kLine = RGB(226, 232, 240);
constexpr COLORREF kInk = RGB(15, 23, 42);
constexpr COLORREF kMuted = RGB(100, 116, 139);
constexpr COLORREF kBlue = RGB(27, 95, 234);
constexpr COLORREF kWarn = RGB(180, 83, 9);
constexpr COLORREF kTrack = RGB(226, 232, 240);
constexpr UINT_PTR kTimerMemory = 1;
constexpr int kIdExport = 1001;
constexpr int kIdAbout = 1002;
constexpr int kIdExit = 1003;
constexpr int kIdList = 2001;
constexpr int kIdDetail = 2002;

struct MemorySnapshot {
    uint64_t totalPhys = 0;
    uint64_t availPhys = 0;
    uint32_t loadPercent = 0;
    uint64_t commitLimit = 0;
    uint64_t commitAvail = 0;
    uint64_t virtualTotal = 0;
    uint64_t virtualAvail = 0;
    bool hasFirmwareInstalled = false;
    uint64_t firmwareInstalledBytes = 0;
};

struct App {
    HINSTANCE inst = nullptr;
    HWND hwnd = nullptr;
    HWND list = nullptr;
    HWND detail = nullptr;
    HWND btnExport = nullptr;
    HWND btnAbout = nullptr;
    HWND status = nullptr;
    HFONT fontUi = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontBig = nullptr;
    HFONT fontSmall = nullptr;
    HBRUSH brushBg = nullptr;
    HBRUSH brushCard = nullptr;
    HBRUSH brushBlue = nullptr;
    HBRUSH brushTrack = nullptr;
    HBRUSH brushWhite = nullptr;
    HICON iconBig = nullptr;
    HICON iconSmall = nullptr;
    std::wstring face;
    int dpi = 96;
    RECT overviewRect{};
    RECT slotLabelRect{};
    RECT detailLabelRect{};
    SmbiosInfo info;
    MemorySnapshot mem;
    std::vector<SlotView> slots;
    std::string summary;
    std::string warning;
    uint64_t moduleBytes = 0;
    uint64_t maxCapacity = 0;
};

struct AboutState {
    HFONT titleFont = nullptr;
    HFONT bodyFont = nullptr;
    HBRUSH white = nullptr;
    HICON icon = nullptr;
    HWND ok = nullptr;
    std::wstring face;
    int dpi = 96;
};

int Scale(const App* app, int px) { return MulDiv(px, app->dpi, 96); }

template <typename Fn>
Fn LoadProc(HMODULE module, const char* name) {
    FARPROC proc = GetProcAddress(module, name);
    Fn function = nullptr;
    static_assert(sizeof(function) == sizeof(proc), "function pointer size");
    if (proc != nullptr) {
        std::memcpy(&function, &proc, sizeof(function));
    }
    return function;
}

std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (count <= 0) {
        return {};
    }
    std::wstring wide(static_cast<size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), count);
    return wide;
}

std::wstring ToCrLf(std::wstring text) {
    std::wstring out;
    out.reserve(text.size() + 8);
    for (wchar_t ch : text) {
        if (ch == L'\n') {
            out += L"\r\n";
        } else {
            out += ch;
        }
    }
    return out;
}

std::wstring LastErrorText() {
    const DWORD code = GetLastError();
    wchar_t* buffer = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD length = FormatMessageW(flags, nullptr, code, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::wstring text = L"错误 " + std::to_wstring(code);
    if (length != 0 && buffer != nullptr) {
        text += L": ";
        text.append(buffer, length);
        LocalFree(buffer);
    }
    while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ')) {
        text.pop_back();
    }
    return text;
}

int CALLBACK FindFontProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM param) {
    *reinterpret_cast<bool*>(param) = true;
    return 0;
}

bool FontInstalled(const wchar_t* face) {
    HDC dc = GetDC(nullptr);
    LOGFONTW logFont{};
    logFont.lfCharSet = DEFAULT_CHARSET;
    wcsncpy(logFont.lfFaceName, face, LF_FACESIZE - 1);
    bool found = false;
    EnumFontFamiliesExW(dc, &logFont, FindFontProc, reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, dc);
    return found;
}

std::wstring ChooseFace() {
    const wchar_t* faces[] = {L"Microsoft YaHei UI", L"Microsoft YaHei", L"Noto Sans CJK SC",
                              L"WenQuanYi Micro Hei", L"Segoe UI", L"Tahoma"};
    for (const wchar_t* face : faces) {
        if (FontInstalled(face)) {
            return face;
        }
    }
    return L"Segoe UI";
}

HFONT MakeFont(int pixelHeight, int weight, const std::wstring& face) {
    return CreateFontW(-pixelHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face.c_str());
}

void EnableDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    auto setContext = LoadProc<BOOL(WINAPI*)(HANDLE)>(user32, "SetProcessDpiAwarenessContext");
    if (setContext != nullptr) {
        if (setContext(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) {
            return;
        }
        if (setContext(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-3)))) {
            return;
        }
    }
    auto setAware = LoadProc<BOOL(WINAPI*)()>(user32, "SetProcessDPIAware");
    if (setAware != nullptr) {
        setAware();
    }
}

int SystemDpi() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    auto getSystem = LoadProc<UINT(WINAPI*)()>(user32, "GetDpiForSystem");
    if (getSystem != nullptr) {
        return static_cast<int>(getSystem());
    }
    return 96;
}

int WindowDpi(HWND hwnd, int fallback) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    auto getWindow = LoadProc<UINT(WINAPI*)(HWND)>(user32, "GetDpiForWindow");
    if (getWindow != nullptr) {
        const UINT dpi = getWindow(hwnd);
        if (dpi != 0) {
            return static_cast<int>(dpi);
        }
    }
    return fallback;
}

void ReadVolatileMemory(MemorySnapshot& mem) {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) {
        mem.totalPhys = status.ullTotalPhys;
        mem.availPhys = status.ullAvailPhys;
        mem.loadPercent = status.dwMemoryLoad;
        mem.commitLimit = status.ullTotalPageFile;
        mem.commitAvail = status.ullAvailPageFile;
        mem.virtualTotal = status.ullTotalVirtual;
        mem.virtualAvail = status.ullAvailVirtual;
    }
}

void ReadInstalledMemory(MemorySnapshot& mem) {
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    auto getInstalled = LoadProc<BOOL(WINAPI*)(PULONGLONG)>(kernel, "GetPhysicallyInstalledSystemMemory");
    ULONGLONG kilobytes = 0;
    if (getInstalled != nullptr && getInstalled(&kilobytes)) {
        mem.hasFirmwareInstalled = true;
        mem.firmwareInstalledBytes = kilobytes * 1024ull;
    }
}

void ReadFirmware(SmbiosInfo& info, std::string& warning) {
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    auto getTable = LoadProc<UINT(WINAPI*)(DWORD, DWORD, PVOID, DWORD)>(kernel, "GetSystemFirmwareTable");
    if (getTable == nullptr) {
        warning = "当前系统没有 GetSystemFirmwareTable。内存概览仍来自操作系统。";
        return;
    }
    const DWORD provider = 0x52534D42u;
    const UINT bytes = getTable(provider, 0, nullptr, 0);
    if (bytes < 8 || bytes > 16u * 1024u * 1024u) {
        warning = "无法读取 SMBIOS（错误 " + std::to_string(GetLastError()) + "）。内存概览仍来自操作系统。";
        return;
    }
    std::vector<uint8_t> buffer(bytes);
    const UINT got = getTable(provider, 0, buffer.data(), bytes);
    if (got < 8) {
        warning = "读取 SMBIOS 失败（错误 " + std::to_string(GetLastError()) + "）。内存概览仍来自操作系统。";
        return;
    }
    info = ParseFirmwareTable(buffer.data(), got);
}

uint64_t SumModules(const SmbiosInfo& info) {
    uint64_t sum = 0;
    for (const MemoryDeviceInfo& dev : info.devices) {
        if (dev.installed && !dev.sizeUnknown) {
            sum += dev.sizeBytes;
        }
    }
    return sum;
}

uint64_t SumCapacity(const SmbiosInfo& info) {
    uint64_t sum = 0;
    for (const MemoryArrayInfo& array : info.arrays) {
        sum += array.maxCapacityBytes;
    }
    return sum;
}

void UpdateSummary(App* app) {
    int installed = 0;
    for (const SlotView& slot : app->slots) {
        if (slot.installed) {
            ++installed;
        }
    }
    SummaryInput input;
    input.moduleBytes = app->moduleBytes;
    input.slots = static_cast<int>(app->slots.size());
    input.installed = installed;
    input.empty = input.slots - installed;
    input.hasFirmwareInstalled = app->mem.hasFirmwareInstalled;
    input.firmwareInstalledBytes = app->mem.firmwareInstalledBytes;
    input.commitLimit = app->mem.commitLimit;
    input.maxCapacity = app->maxCapacity;
    app->summary = BuildSummary(input);
}

std::wstring ExeDirectory() {
    DWORD capacity = 32768;
    std::wstring path(capacity, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), capacity);
    if (length == 0 || length >= capacity) {
        return L".";
    }
    path.resize(length);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        return L".";
    }
    return path.substr(0, slash);
}

std::wstring UniqueExportPath(const std::wstring& directory, const SYSTEMTIME& time) {
    wchar_t stamp[32];
    wsprintfW(stamp, L"%04u%02u%02u-%02u%02u%02u", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
              time.wSecond);
    const std::wstring base = directory + L"\\meminfo-" + stamp;
    std::wstring path = base + L".txt";
    for (int extra = 2; extra < 1000; ++extra) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
            return path;
        }
        path = base + L"-" + std::to_wstring(extra) + L".txt";
    }
    return path;
}

bool WriteAll(HANDLE file, const void* data, size_t size) {
    const auto* cursor = static_cast<const unsigned char*>(data);
    while (size > 0) {
        const DWORD chunk = size > (1u << 20) ? (1u << 20) : static_cast<DWORD>(size);
        DWORD written = 0;
        if (!WriteFile(file, cursor, chunk, &written, nullptr) || written == 0) {
            return false;
        }
        cursor += written;
        size -= written;
    }
    return true;
}

void DrawUtf8(HDC dc, const std::string& text, RECT rect, COLORREF color, HFONT font, UINT format) {
    const std::wstring wide = Utf8ToWide(text);
    const HFONT previous = static_cast<HFONT>(SelectObject(dc, font));
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    RECT copy = rect;
    DrawTextW(dc, wide.c_str(), static_cast<int>(wide.size()), &copy, format);
    SelectObject(dc, previous);
}

void ApplyFonts(App* app) {
    const HWND windows[] = {app->list, app->detail, app->btnExport, app->btnAbout, app->status};
    for (HWND window : windows) {
        if (window != nullptr) {
            SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(app->fontUi), TRUE);
        }
    }
    if (app->list != nullptr) {
        HWND header = ListView_GetHeader(app->list);
        if (header != nullptr) {
            SendMessageW(header, WM_SETFONT, reinterpret_cast<WPARAM>(app->fontUi), TRUE);
        }
    }
}

void RebuildFonts(App* app) {
    if (app->fontUi != nullptr) {
        DeleteObject(app->fontUi);
    }
    if (app->fontBold != nullptr) {
        DeleteObject(app->fontBold);
    }
    if (app->fontBig != nullptr) {
        DeleteObject(app->fontBig);
    }
    if (app->fontSmall != nullptr) {
        DeleteObject(app->fontSmall);
    }
    app->fontUi = MakeFont(Scale(app, 15), FW_NORMAL, app->face);
    app->fontBold = MakeFont(Scale(app, 16), FW_SEMIBOLD, app->face);
    app->fontBig = MakeFont(Scale(app, 24), FW_BOLD, app->face);
    app->fontSmall = MakeFont(Scale(app, 13), FW_NORMAL, app->face);
    ApplyFonts(app);
}

void ResizeColumns(App* app) {
    if (app->list == nullptr) {
        return;
    }
    RECT rect{};
    GetClientRect(app->list, &rect);
    const int weights[8] = {16, 14, 10, 10, 12, 10, 18, 16};
    int sum = 0;
    for (int weight : weights) {
        sum += weight;
    }
    const int usable = rect.right - Scale(app, 8);
    if (usable < Scale(app, 700)) {
        const int minimums[8] = {130, 110, 90, 80, 110, 90, 170, 130};
        for (int i = 0; i < 8; ++i) {
            ListView_SetColumnWidth(app->list, i, Scale(app, minimums[i]));
        }
        return;
    }
    for (int i = 0; i < 8; ++i) {
        ListView_SetColumnWidth(app->list, i, usable * weights[i] / sum);
    }
}

void Layout(App* app) {
    if (app->hwnd == nullptr || app->list == nullptr) {
        return;
    }
    RECT client{};
    GetClientRect(app->hwnd, &client);
    const int margin = Scale(app, 16);
    const int gap = Scale(app, 10);
    int y = margin;
    const int buttonWidth = Scale(app, 108);
    const int buttonHeight = Scale(app, 34);
    MoveWindow(app->btnExport, margin, y, buttonWidth, buttonHeight, TRUE);
    MoveWindow(app->btnAbout, margin + buttonWidth + Scale(app, 8), y, buttonWidth, buttonHeight, TRUE);
    y += buttonHeight + gap;

    const int overviewHeight = Scale(app, 200);
    app->overviewRect = RECT{margin, y, client.right - margin, y + overviewHeight};
    y += overviewHeight + gap;
    app->slotLabelRect = RECT{margin, y, client.right - margin, y + Scale(app, 24)};
    y += Scale(app, 24);

    const int statusHeight = Scale(app, 22);
    const int bottom = client.bottom - margin;
    const int statusTop = bottom - statusHeight;
    int detailHeight = Scale(app, 180);
    int detailTop = statusTop - gap - detailHeight;
    int detailLabelTop = detailTop - Scale(app, 24);
    const int listTop = y;
    int listHeight = detailLabelTop - gap - listTop;
    if (listHeight < Scale(app, 96)) {
        listHeight = Scale(app, 96);
        detailLabelTop = listTop + listHeight + gap;
        detailTop = detailLabelTop + Scale(app, 24);
        detailHeight = statusTop - gap - detailTop;
        if (detailHeight < Scale(app, 72)) {
            detailHeight = Scale(app, 72);
        }
    }
    MoveWindow(app->list, margin, listTop, client.right - margin * 2, listHeight, TRUE);
    app->detailLabelRect = RECT{margin, detailLabelTop, client.right - margin, detailLabelTop + Scale(app, 24)};
    MoveWindow(app->detail, margin, detailTop, client.right - margin * 2, detailHeight, TRUE);
    MoveWindow(app->status, margin, statusTop, client.right - margin * 2, statusHeight, TRUE);
    ResizeColumns(app);
}

void ShowDetail(App* app, int index) {
    std::string text;
    if (index >= 0 && index < static_cast<int>(app->slots.size())) {
        text = app->slots[static_cast<size_t>(index)].detail;
    } else if (!app->warning.empty()) {
        text = app->warning;
    } else if (app->slots.empty()) {
        text = "固件表中没有内存插槽记录。";
    } else {
        text = "请选择一个内存插槽。";
    }
    const std::wstring wide = ToCrLf(Utf8ToWide(text));
    SetWindowTextW(app->detail, wide.c_str());
    SendMessageW(app->detail, EM_SETSEL, 0, 0);
}

void FillList(App* app) {
    SendMessageW(app->list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(app->list);
    for (int i = 0; i < static_cast<int>(app->slots.size()); ++i) {
        const SlotView& slot = app->slots[static_cast<size_t>(i)];
        std::wstring first = Utf8ToWide(slot.cells[0]);
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = i;
        item.pszText = first.data();
        item.lParam = i;
        ListView_InsertItem(app->list, &item);
        for (int column = 1; column < 8; ++column) {
            std::wstring cell = Utf8ToWide(slot.cells[column]);
            ListView_SetItemText(app->list, i, column, cell.data());
        }
    }
    SendMessageW(app->list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(app->list, nullptr, TRUE);
    if (!app->slots.empty()) {
        ListView_SetItemState(app->list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(app->list, 0, FALSE);
        ShowDetail(app, 0);
    } else {
        ShowDetail(app, -1);
    }
}

void SetStatus(App* app) {
    std::string text;
    if (!app->warning.empty() && app->slots.empty()) {
        text = app->warning;
    } else {
        int installed = 0;
        for (const SlotView& slot : app->slots) {
            if (slot.installed) {
                ++installed;
            }
        }
        const int empty = static_cast<int>(app->slots.size()) - installed;
        text = "共 " + std::to_string(app->slots.size()) + " 个插槽，已安装 " + std::to_string(installed) + "，空槽 " +
               std::to_string(empty);
    }
    const std::wstring wide = Utf8ToWide(text);
    SetWindowTextW(app->status, wide.c_str());
}

void CreateColumns(App* app) {
    for (int i = 0; i < 8; ++i) {
        std::wstring title = Utf8ToWide(kColumns[i]);
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        column.fmt = LVCFMT_LEFT;
        column.cx = Scale(app, 100);
        column.pszText = title.data();
        ListView_InsertColumn(app->list, i, &column);
    }
}

void OnCreate(App* app, HWND hwnd) {
    app->hwnd = hwnd;
    app->dpi = WindowDpi(hwnd, app->dpi);
    const HINSTANCE inst = app->inst;
    const std::wstring exportText = Utf8ToWide("导出");
    const std::wstring aboutText = Utf8ToWide("关于");
    app->btnExport = CreateWindowExW(0, L"BUTTON", exportText.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10,
                                      hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdExport)), inst, nullptr);
    app->btnAbout = CreateWindowExW(0, L"BUTTON", aboutText.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10,
                                     hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdAbout)), inst, nullptr);
    app->list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, 0,
                                 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdList)), inst, nullptr);
    app->detail = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                                       ES_AUTOVSCROLL,
                                   0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdDetail)), inst,
                                   nullptr);
    app->status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS |
                                                          SS_NOPREFIX,
                                   0, 0, 10, 10, hwnd, nullptr, inst, nullptr);
    ListView_SetExtendedListViewStyle(app->list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER |
                                                      LVS_EX_LABELTIP);
    SetWindowTheme(app->list, L"Explorer", nullptr);
    ListView_SetBkColor(app->list, RGB(255, 255, 255));
    ListView_SetTextBkColor(app->list, RGB(255, 255, 255));
    ListView_SetTextColor(app->list, kInk);
    SendMessageW(app->detail, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(8, 8));
    RebuildFonts(app);
    CreateColumns(app);
    FillList(app);
    SetStatus(app);
    Layout(app);
    SetTimer(hwnd, kTimerMemory, 1000, nullptr);
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(app->iconBig));
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(app->iconSmall));
    SetWindowTextW(hwnd, L"meminfo");
}

void PaintOverview(App* app, HDC dc) {
    const RECT rect = app->overviewRect;
    if (rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }
    const int radius = Scale(app, 16);
    HPEN pen = CreatePen(PS_SOLID, 1, kLine);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, app->brushCard);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    const UINT single = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS;
    RECT title = rect;
    title.left += Scale(app, 20);
    title.top += Scale(app, 12);
    title.right -= Scale(app, 20);
    title.bottom = title.top + Scale(app, 28);
    DrawUtf8(dc, "内存概览", title, kBlue, app->fontBold, single | DT_LEFT);
    std::string version = "SMBIOS 不可用";
    if (app->info.major != 0 || app->info.minor != 0) {
        version = "SMBIOS " + std::to_string(app->info.major) + "." + std::to_string(app->info.minor);
    }
    DrawUtf8(dc, version, title, kMuted, app->fontSmall, single | DT_RIGHT);

    const uint64_t used = app->mem.totalPhys >= app->mem.availPhys ? app->mem.totalPhys - app->mem.availPhys : 0;
    const std::string values[4] = {FormatBytes(app->mem.totalPhys), FormatBytes(used), FormatBytes(app->mem.availPhys),
                                    std::to_string(app->mem.loadPercent) + "%"};
    const char* labels[4] = {"物理内存", "已用", "可用", "使用率"};
    const int left = rect.left + Scale(app, 20);
    const int right = rect.right - Scale(app, 20);
    const int columnWidth = (right - left) / 4;
    const int numberTop = rect.top + Scale(app, 50);
    for (int i = 0; i < 4; ++i) {
        RECT valueRect{left + i * columnWidth, numberTop, left + (i + 1) * columnWidth - Scale(app, 8),
                       numberTop + Scale(app, 32)};
        DrawUtf8(dc, values[i], valueRect, kInk, app->fontBig, single | DT_LEFT);
        RECT labelRect{valueRect.left, numberTop + Scale(app, 32), valueRect.right, numberTop + Scale(app, 54)};
        DrawUtf8(dc, labels[i], labelRect, kMuted, app->fontSmall, single | DT_LEFT);
    }

    RECT summary{left, numberTop + Scale(app, 62), right, numberTop + Scale(app, 84)};
    DrawUtf8(dc, app->summary, summary, kMuted, app->fontSmall, single | DT_LEFT);
    if (!app->warning.empty()) {
        RECT warn{left, numberTop + Scale(app, 84), right, numberTop + Scale(app, 106)};
        DrawUtf8(dc, app->warning, warn, kWarn, app->fontSmall, single | DT_LEFT);
    }

    RECT bar{left, rect.bottom - Scale(app, 22), right, rect.bottom - Scale(app, 12)};
    FillRect(dc, &bar, app->brushTrack);
    int load = static_cast<int>(app->mem.loadPercent);
    if (load < 0) {
        load = 0;
    }
    if (load > 100) {
        load = 100;
    }
    if (load > 0 && bar.right > bar.left) {
        RECT fill = bar;
        fill.right = fill.left + (fill.right - fill.left) * load / 100;
        if (fill.right > fill.left) {
            FillRect(dc, &fill, app->brushBlue);
        }
    }
}

void PaintWindow(App* app, HDC dc, const RECT& client) {
    FillRect(dc, &client, app->brushBg);
    PaintOverview(app, dc);
    const UINT format = DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX;
    DrawUtf8(dc, "内存插槽", app->slotLabelRect, kInk, app->fontBold, format);
    DrawUtf8(dc, "详细信息", app->detailLabelRect, kInk, app->fontBold, format);
}

LRESULT OnCustomDraw(App* app, NMLVCUSTOMDRAW* draw) {
    switch (draw->nmcd.dwDrawStage) {
        case CDDS_PREPAINT:
            return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT:
            return CDRF_NOTIFYSUBITEMDRAW;
        case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
            const int index = static_cast<int>(draw->nmcd.dwItemSpec);
            if (index >= 0 && index < static_cast<int>(app->slots.size()) &&
                !app->slots[static_cast<size_t>(index)].installed &&
                (draw->nmcd.uItemState & CDIS_SELECTED) == 0) {
                draw->clrText = RGB(148, 163, 184);
            }
            return CDRF_DODEFAULT;
        }
        default:
            return CDRF_DODEFAULT;
    }
}

void OnItemChanged(App* app, const NMLISTVIEW* view) {
    if ((view->uChanged & LVIF_STATE) == 0) {
        return;
    }
    if ((view->uNewState & LVIS_SELECTED) == 0) {
        return;
    }
    ShowDetail(app, view->iItem);
}

bool ExportReport(App* app) {
    ReadVolatileMemory(app->mem);
    UpdateSummary(app);
    InvalidateRect(app->hwnd, nullptr, FALSE);
    SYSTEMTIME time{};
    GetLocalTime(&time);
    char when[40];
    std::snprintf(when, sizeof(when), "%04u-%02u-%02u %02u:%02u:%02u", time.wYear, time.wMonth, time.wDay, time.wHour,
                  time.wMinute, time.wSecond);
    ExportInput input;
    input.totalPhys = app->mem.totalPhys;
    input.availPhys = app->mem.availPhys;
    input.loadPercent = app->mem.loadPercent;
    input.commitLimit = app->mem.commitLimit;
    input.commitAvail = app->mem.commitAvail;
    input.virtualTotal = app->mem.virtualTotal;
    input.virtualAvail = app->mem.virtualAvail;
    input.hasFirmwareInstalled = app->mem.hasFirmwareInstalled;
    input.firmwareInstalledBytes = app->mem.firmwareInstalledBytes;
    input.when = when;
    input.warning = app->warning;
    const std::string text = BuildExportText(input, app->info);
    const std::wstring path = UniqueExportPath(ExeDirectory(), time);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const std::wstring message = Utf8ToWide("无法在程序目录创建导出文件。\n") + LastErrorText();
        MessageBoxW(app->hwnd, message.c_str(), Utf8ToWide("导出失败").c_str(), MB_OK | MB_ICONERROR);
        return false;
    }
    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    bool ok = WriteAll(file, bom, sizeof(bom));
    if (ok && !text.empty()) {
        ok = WriteAll(file, text.data(), text.size());
    }
    CloseHandle(file);
    if (!ok) {
        const std::wstring message = Utf8ToWide("写入导出文件失败。\n") + LastErrorText();
        MessageBoxW(app->hwnd, message.c_str(), Utf8ToWide("导出失败").c_str(), MB_OK | MB_ICONERROR);
        return false;
    }
    const std::wstring done = Utf8ToWide("已导出到:\n") + path;
    SetWindowTextW(app->status, (Utf8ToWide("已导出 ") + path.substr(path.find_last_of(L"\\/") + 1)).c_str());
    MessageBoxW(app->hwnd, done.c_str(), Utf8ToWide("导出").c_str(), MB_OK | MB_ICONINFORMATION);
    return true;
}

LRESULT CALLBACK AboutProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* created = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created->lpCreateParams));
        return TRUE;
    }
    auto* state = reinterpret_cast<AboutState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* created = reinterpret_cast<CREATESTRUCTW*>(lParam);
            state = reinterpret_cast<AboutState*>(created->lpCreateParams);
            const std::wstring okText = Utf8ToWide("确定");
            state->ok = CreateWindowExW(0, L"BUTTON", okText.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                         0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
                                         created->hInstance, nullptr);
            const std::wstring title = L"meminfo";
            const std::wstring subtitle = Utf8ToWide("内存信息工具");
            const std::wstring author = Utf8ToWide(std::string("作者: ") + kAuthor);
            const std::wstring date = Utf8ToWide(std::string("日期: ") + kAboutDate);
            auto add = [&](const std::wstring& text, int x, int y, int w, int h, HFONT font) {
                HWND label = CreateWindowExW(0, L"STATIC", text.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, x,
                                              y, w, h, hwnd, nullptr, created->hInstance, nullptr);
                SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
            };
            const int x = MulDiv(112, state->dpi, 96);
            add(title, x, MulDiv(24, state->dpi, 96), MulDiv(320, state->dpi, 96), MulDiv(32, state->dpi, 96),
                state->titleFont);
            add(subtitle, x, MulDiv(58, state->dpi, 96), MulDiv(320, state->dpi, 96), MulDiv(24, state->dpi, 96),
                state->bodyFont);
            add(author, x, MulDiv(108, state->dpi, 96), MulDiv(330, state->dpi, 96), MulDiv(24, state->dpi, 96),
                state->bodyFont);
            add(date, x, MulDiv(136, state->dpi, 96), MulDiv(330, state->dpi, 96), MulDiv(24, state->dpi, 96),
                state->bodyFont);
            if (state->icon != nullptr) {
                HWND icon = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | SS_ICON, MulDiv(24, state->dpi, 96),
                                             MulDiv(24, state->dpi, 96), MulDiv(64, state->dpi, 96),
                                             MulDiv(64, state->dpi, 96), hwnd, nullptr, created->hInstance, nullptr);
                SendMessageW(icon, STM_SETICON, reinterpret_cast<WPARAM>(state->icon), 0);
            }
            SendMessageW(state->ok, WM_SETFONT, reinterpret_cast<WPARAM>(state->bodyFont), TRUE);
            RECT client{};
            GetClientRect(hwnd, &client);
            const int buttonWidth = MulDiv(96, state->dpi, 96);
            const int buttonHeight = MulDiv(32, state->dpi, 96);
            MoveWindow(state->ok, client.right - buttonWidth - MulDiv(20, state->dpi, 96),
                       client.bottom - buttonHeight - MulDiv(18, state->dpi, 96), buttonWidth, buttonHeight, TRUE);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK && HIWORD(wParam) == 0) {
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE || wParam == VK_RETURN) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, kInk);
            SetBkMode(dc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(state->white);
        }
        case WM_ERASEBKGND: {
            RECT client{};
            GetClientRect(hwnd, &client);
            FillRect(reinterpret_cast<HDC>(wParam), &client, state->white);
            return 1;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowAbout(App* app) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW klass{};
        klass.cbSize = sizeof(klass);
        klass.lpfnWndProc = AboutProc;
        klass.hInstance = app->inst;
        klass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        klass.lpszClassName = L"MeminfoAboutWnd";
        klass.hIcon = app->iconSmall;
        if (RegisterClassExW(&klass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return;
        }
        registered = true;
    }
    AboutState state;
    state.face = app->face;
    state.dpi = app->dpi;
    state.white = CreateSolidBrush(RGB(255, 255, 255));
    state.titleFont = MakeFont(MulDiv(22, state.dpi, 96), FW_BOLD, state.face);
    state.bodyFont = MakeFont(MulDiv(16, state.dpi, 96), FW_NORMAL, state.face);
    state.icon = static_cast<HICON>(LoadImageW(app->inst, MAKEINTRESOURCEW(1), IMAGE_ICON, MulDiv(64, state.dpi, 96),
                                                MulDiv(64, state.dpi, 96), LR_DEFAULTCOLOR));
    RECT wanted{0, 0, MulDiv(480, state.dpi, 96), MulDiv(250, state.dpi, 96)};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRect(&wanted, style, FALSE);
    RECT parent{};
    GetWindowRect(app->hwnd, &parent);
    const int width = wanted.right - wanted.left;
    const int height = wanted.bottom - wanted.top;
    int x = parent.left + ((parent.right - parent.left) - width) / 2;
    int y = parent.top + ((parent.bottom - parent.top) - height) / 2;
    if (x < 0) {
        x = 0;
    }
    if (y < 0) {
        y = 0;
    }
    EnableWindow(app->hwnd, FALSE);
    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, L"MeminfoAboutWnd", Utf8ToWide("关于").c_str(), style, x, y, width,
                                   height, app->hwnd, nullptr, app->inst, &state);
    if (dialog == nullptr) {
        EnableWindow(app->hwnd, TRUE);
        SetForegroundWindow(app->hwnd);
    } else {
        SendMessageW(dialog, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(app->iconBig));
        SendMessageW(dialog, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(app->iconSmall));
        ShowWindow(dialog, SW_SHOW);
        UpdateWindow(dialog);
        MSG message;
        while (IsWindow(dialog) && GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (message.message == WM_QUIT) {
                DestroyWindow(dialog);
                PostQuitMessage(static_cast<int>(message.wParam));
                break;
            }
            if (!IsDialogMessageW(dialog, &message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        EnableWindow(app->hwnd, TRUE);
        SetForegroundWindow(app->hwnd);
    }
    if (state.icon != nullptr) {
        DestroyIcon(state.icon);
    }
    DeleteObject(state.titleFont);
    DeleteObject(state.bodyFont);
    DeleteObject(state.white);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* created = reinterpret_cast<CREATESTRUCTW*>(lParam);
        auto* app = reinterpret_cast<App*>(created->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        if (app != nullptr) {
            app->hwnd = hwnd;
        }
        return TRUE;
    }
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE:
            OnCreate(app, hwnd);
            return 0;
        case WM_SIZE:
            Layout(app);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_DPICHANGED: {
            app->dpi = HIWORD(wParam);
            auto* suggested = reinterpret_cast<RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            RebuildFonts(app);
            Layout(app);
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kTimerMemory) {
                ReadVolatileMemory(app->mem);
                UpdateSummary(app);
                InvalidateRect(hwnd, &app->overviewRect, FALSE);
            }
            return 0;
        case WM_COMMAND:
            if (HIWORD(wParam) != 0 || app == nullptr) {
                break;
            }
            switch (LOWORD(wParam)) {
                case kIdExport:
                    ExportReport(app);
                    return 0;
                case kIdAbout:
                    ShowAbout(app);
                    return 0;
                case kIdExit:
                    DestroyWindow(hwnd);
                    return 0;
                default:
                    break;
            }
            break;
        case WM_NOTIFY: {
            auto* header = reinterpret_cast<NMHDR*>(lParam);
            if (app != nullptr && header->hwndFrom == app->list && header->code == NM_CUSTOMDRAW) {
                return OnCustomDraw(app, reinterpret_cast<NMLVCUSTOMDRAW*>(lParam));
            }
            if (app != nullptr && header->hwndFrom == app->list && header->code == LVN_ITEMCHANGED) {
                OnItemChanged(app, reinterpret_cast<const NMLISTVIEW*>(lParam));
                return 0;
            }
            break;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            if (app != nullptr && reinterpret_cast<HWND>(lParam) == app->status) {
                SetTextColor(dc, kMuted);
            } else {
                SetTextColor(dc, kInk);
            }
            SetBkMode(dc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(app->brushBg);
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, kInk);
            SetBkColor(dc, RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(app->brushWhite);
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(hwnd, &paint);
            RECT client{};
            GetClientRect(hwnd, &client);
            HDC memory = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, client.right, client.bottom);
            HGDIOBJ old = SelectObject(memory, bitmap);
            PaintWindow(app, memory, client);
            BitBlt(dc, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
            SelectObject(memory, old);
            DeleteObject(bitmap);
            DeleteDC(memory);
            EndPaint(hwnd, &paint);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            const int dpi = app != nullptr ? app->dpi : 96;
            info->ptMinTrackSize.x = MulDiv(860, dpi, 96);
            info->ptMinTrackSize.y = MulDiv(640, dpi, 96);
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd, kTimerMemory);
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

HMENU BuildMenu() {
    const std::wstring fileTitle = Utf8ToWide("文件(&F)");
    const std::wstring exportTitle = Utf8ToWide("导出(&E)");
    const std::wstring exitTitle = Utf8ToWide("退出(&X)");
    const std::wstring helpTitle = Utf8ToWide("帮助(&H)");
    const std::wstring aboutTitle = Utf8ToWide("关于(&A)");
    HMENU menu = CreateMenu();
    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, kIdExport, exportTitle.c_str());
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, kIdExit, exitTitle.c_str());
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), fileTitle.c_str());
    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, kIdAbout, aboutTitle.c_str());
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(help), helpTitle.c_str());
    return menu;
}

void ReleaseGraphics(App* app) {
    if (app->fontUi != nullptr) {
        DeleteObject(app->fontUi);
    }
    if (app->fontBold != nullptr) {
        DeleteObject(app->fontBold);
    }
    if (app->fontBig != nullptr) {
        DeleteObject(app->fontBig);
    }
    if (app->fontSmall != nullptr) {
        DeleteObject(app->fontSmall);
    }
    if (app->brushBg != nullptr) {
        DeleteObject(app->brushBg);
    }
    if (app->brushCard != nullptr) {
        DeleteObject(app->brushCard);
    }
    if (app->brushBlue != nullptr) {
        DeleteObject(app->brushBlue);
    }
    if (app->brushTrack != nullptr) {
        DeleteObject(app->brushTrack);
    }
    if (app->brushWhite != nullptr) {
        DeleteObject(app->brushWhite);
    }
    if (app->iconBig != nullptr) {
        DestroyIcon(app->iconBig);
    }
    if (app->iconSmall != nullptr) {
        DestroyIcon(app->iconSmall);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    EnableDpiAwareness();
    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&controls);

    auto app = std::make_unique<App>();
    app->inst = inst;
    app->dpi = SystemDpi();
    app->face = ChooseFace();
    RebuildFonts(app.get());
    app->brushBg = CreateSolidBrush(kBg);
    app->brushCard = CreateSolidBrush(kCard);
    app->brushBlue = CreateSolidBrush(kBlue);
    app->brushTrack = CreateSolidBrush(kTrack);
    app->brushWhite = CreateSolidBrush(RGB(255, 255, 255));
    const int bigEdge = app->dpi >= 144 ? 64 : 32;
    const int smallEdge = app->dpi >= 144 ? 32 : 16;
    app->iconBig = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, bigEdge, bigEdge, LR_DEFAULTCOLOR));
    app->iconSmall =
        static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, smallEdge, smallEdge, LR_DEFAULTCOLOR));
    ReadVolatileMemory(app->mem);
    ReadInstalledMemory(app->mem);
    ReadFirmware(app->info, app->warning);
    app->slots = BuildSlots(app->info);
    app->moduleBytes = SumModules(app->info);
    app->maxCapacity = SumCapacity(app->info);
    UpdateSummary(app.get());

    WNDCLASSEXW klass{};
    klass.cbSize = sizeof(klass);
    klass.style = CS_HREDRAW | CS_VREDRAW;
    klass.lpfnWndProc = WndProc;
    klass.hInstance = inst;
    klass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    klass.hbrBackground = app->brushBg;
    klass.hIcon = app->iconBig;
    klass.hIconSm = app->iconSmall;
    klass.lpszClassName = L"MeminfoMainWnd";
    if (RegisterClassExW(&klass) == 0) {
        MessageBoxW(nullptr, Utf8ToWide("无法注册窗口类。").c_str(), L"meminfo", MB_OK | MB_ICONERROR);
        ReleaseGraphics(app.get());
        return 1;
    }

    RECT wanted{0, 0, MulDiv(1040, app->dpi, 96), MulDiv(760, app->dpi, 96)};
    const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    AdjustWindowRect(&wanted, style, TRUE);
    int width = wanted.right - wanted.left;
    int height = wanted.bottom - wanted.top;
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);
    if (width > screenW - 40) {
        width = screenW - 40;
    }
    if (height > screenH - 80) {
        height = screenH - 80;
    }
    const int x = (screenW - width) / 2;
    const int y = (screenH - height) / 2;
    HWND hwnd = CreateWindowExW(0, L"MeminfoMainWnd", L"meminfo", style, x, y, width, height, nullptr, BuildMenu(), inst,
                                 app.get());
    if (hwnd == nullptr) {
        MessageBoxW(nullptr, Utf8ToWide("无法创建窗口。").c_str(), L"meminfo", MB_OK | MB_ICONERROR);
        UnregisterClassW(L"MeminfoMainWnd", inst);
        ReleaseGraphics(app.get());
        return 1;
    }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    SetWindowTextW(hwnd, L"meminfo");

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    UnregisterClassW(L"MeminfoMainWnd", inst);
    UnregisterClassW(L"MeminfoAboutWnd", inst);
    ReleaseGraphics(app.get());
    return static_cast<int>(message.wParam);
}

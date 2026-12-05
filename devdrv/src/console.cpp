#include "devdrv/console.hpp"

#include <iostream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace devdrv {
namespace {

#if defined(_WIN32)

std::wstring Utf8ToWide(const std::string& text) {
  if (text.empty()) {
    return {};
  }
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                       static_cast<int>(text.size()), nullptr, 0);
  if (size <= 0) {
    return {};
  }
  std::wstring wide(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                      wide.data(), size);
  return wide;
}

std::wstring WithCarriageReturns(const std::wstring& text) {
  std::wstring out;
  out.reserve(text.size());
  for (wchar_t ch : text) {
    if (ch == L'\n') {
      out += L"\r\n";
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

void WriteHandle(HANDLE handle, FILE* fallback, const std::string& utf8) {
  DWORD mode = 0;
  if (handle != INVALID_HANDLE_VALUE && handle != nullptr && GetConsoleMode(handle, &mode)) {
    const std::wstring wide = WithCarriageReturns(Utf8ToWide(utf8));
    DWORD written = 0;
    if (!wide.empty() &&
        WriteConsoleW(handle, wide.data(), static_cast<DWORD>(wide.size()), &written, nullptr)) {
      return;
    }
  }
  std::fwrite(utf8.data(), 1, utf8.size(), fallback);
  std::fflush(fallback);
}

#endif

}  // namespace

void PrepareConsole() {
#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
#endif
}

void WriteOut(const std::string& utf8) {
#if defined(_WIN32)
  WriteHandle(GetStdHandle(STD_OUTPUT_HANDLE), stdout, utf8);
#else
  std::fwrite(utf8.data(), 1, utf8.size(), stdout);
  std::fflush(stdout);
#endif
}

void WriteErr(const std::string& utf8) {
#if defined(_WIN32)
  WriteHandle(GetStdHandle(STD_ERROR_HANDLE), stderr, utf8);
#else
  std::fwrite(utf8.data(), 1, utf8.size(), stderr);
  std::fflush(stderr);
#endif
}

}  // namespace devdrv

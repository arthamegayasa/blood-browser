#include "browser.h"

namespace blood {
namespace {

struct Prompt {
  const Text& title;
  const Text& label;
  const Text& value;
  int length;
  const std::function<Text(const Text&)>& submit;
  HFONT font = nullptr;
};

INT_PTR CALLBACK PromptProc(HWND dialog, UINT msg, WPARAM wp, LPARAM lp) {
  constexpr int kField = 101, kError = 102;
  auto data = reinterpret_cast<Prompt*>(GetWindowLongPtrW(dialog, DWLP_USER));
  if (msg == WM_INITDIALOG) {
    data = reinterpret_cast<Prompt*>(lp);
    SetWindowLongPtrW(dialog, DWLP_USER, lp);
    SetWindowTextW(dialog, data->title.c_str());
    auto px = [dpi = GetDpiForWindow(dialog)](int z) { return MulDiv(z, dpi, 96); };
    RECT owner{}, rc{0, 0, px(456), px(176)};
    GetWindowRect(GetParent(dialog), &owner);
    AdjustWindowRectExForDpi(&rc, static_cast<DWORD>(GetWindowLongPtrW(dialog, GWL_STYLE)), FALSE,
                             static_cast<DWORD>(GetWindowLongPtrW(dialog, GWL_EXSTYLE)),
                             GetDpiForWindow(dialog));
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    SetWindowPos(dialog, nullptr, (owner.left + owner.right - w) / 2, (owner.top + owner.bottom - h) / 2, w,
                 h, SWP_NOZORDER);
    data->font =
        CreateFontW(-px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                    CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    auto add = [&](const wchar_t* cls, const Text& title, DWORD style, int id, int x, int y, int width,
                   int height, DWORD ex = 0) {
      auto control = CreateWindowExW(
          ex, cls, title.c_str(), WS_CHILD | WS_VISIBLE | style, px(x), px(y), px(width), px(height), dialog,
          reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
      SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(data->font), TRUE);
      return control;
    };
    add(L"STATIC", data->label, SS_NOPREFIX, 100, 19, 14, 419, 32);
    auto field =
        add(L"EDIT", data->value, WS_TABSTOP | ES_AUTOHSCROLL, kField, 19, 49, 418, 28, WS_EX_CLIENTEDGE);
    SendMessageW(field, EM_SETLIMITTEXT, data->length, 0);
    SendMessageW(field, EM_SETSEL, 0, -1);
    add(L"STATIC", L"", SS_NOPREFIX, kError, 19, 83, 418, 38);
    add(L"BUTTON", L"Cancel", WS_TABSTOP | BS_PUSHBUTTON, IDCANCEL, 235, 126, 96, 32);
    add(L"BUTTON", L"Save", WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, 341, 126, 96, 32);
    SendMessageW(dialog, DM_SETDEFID, IDOK, 0);
    SetFocus(field);
    return FALSE;
  }
  if (!data) return FALSE;
  if (msg == WM_COMMAND && LOWORD(wp) == IDOK) {
    auto input = GetDlgItem(dialog, kField);
    const auto error = data->submit(ReadEdit(input));
    if (error.empty())
      EndDialog(dialog, IDOK);
    else {
      SetDlgItemTextW(dialog, kError, error.c_str());
      SetFocus(input);
    }
    return TRUE;
  }
  if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL)) {
    EndDialog(dialog, IDCANCEL);
    return TRUE;
  }
  return FALSE;
}
}  // namespace

void Browser::EditText(const Text& title, const Text& label, const Text& initial, int length,
                       const std::function<Text(const Text&)>& submit) {
  struct alignas(DWORD) Template {
    DLGTEMPLATE layout;
    WORD menu, cls, title;
  } form{};
  form.layout.style = DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU;
  form.layout.cx = 280;
  form.layout.cy = 110;
  Prompt prompt{title, label, initial, length, submit};
  const auto result = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &form.layout, window_, PromptProc,
                                              reinterpret_cast<LPARAM>(&prompt));
  if (prompt.font) DeleteObject(prompt.font);
  if (result == -1) Notify(L"Could not open the editor");
}

}  // namespace blood

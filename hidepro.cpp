// hidepro.cpp : Window Hider Program

#include "framework.h"
#include "hidepro.h"
#include <strsafe.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")

#define MAX_LOADSTRING 100
#define CONFIG_FILE L"hidepro.ini"

enum HideMethod {
    HIDE_SHOWWINDOW = 0,
    HIDE_SETWINDOWPOS,
    HIDE_MOVEOFFSCREEN,
    HIDE_TRANSPARENT,
    HIDE_STYLE,
    HIDE_COMBINED
};

struct WindowInfo {
    HWND hwnd;
    DWORD processId;
    std::wstring title;
    std::wstring processName;
    bool isHidden;
    bool isPending;
    HideMethod hideMethod;
    RECT originalRect;
    LONG originalStyle;
    LONG originalExStyle;
    BYTE originalAlpha;
};

HINSTANCE g_hInst;
HWND g_hMainDlg = NULL;
HWND g_hListView = NULL;
NOTIFYICONDATA g_nid = { 0 };
std::vector<WindowInfo> g_windowList;
bool g_isCapturing = false;
HCURSOR g_hCrossCursor = NULL;
UINT_PTR g_timerID = 0;
UINT_PTR g_findTimerID = 0;
HideMethod g_currentHideMethod = HIDE_COMBINED;


// ---------------------------------------------------------------------------
// clearMax v1.46 design standard (2027-01-01 user-confirmed):
// white bg, ink #1F2937, muted #6B7280, square corners (radius 0),
// no shadows (border only), white cards + light border, blue primary,
// white secondary buttons + light border, blue checkbox, list/edit white,
// header #F4F5F7. No rounded/pill elements.
// ---------------------------------------------------------------------------
namespace theme {
const COLORREF kBg       = RGB(255, 255, 255);
const COLORREF kCard     = RGB(255, 255, 255);
const COLORREF kInk      = RGB(31, 41, 55);   // #1F2937
const COLORREF kMuted    = RGB(107, 114, 128); // #6B7280
const COLORREF kLine     = RGB(229, 231, 235); // #E5E7EB
const COLORREF kAccent   = RGB(52, 124, 243);
const COLORREF kTint     = RGB(236, 243, 255);
const COLORREF kRowAlt   = RGB(255, 255, 255); // list stays white
const COLORREF kHeaderBg = RGB(244, 245, 247); // #F4F5F7
const COLORREF kGood     = RGB(22, 163, 74);
const COLORREF kWarn     = RGB(217, 119, 6);

HFONT fontTitle = NULL, fontSection = NULL, fontBody = NULL,
      fontButton = NULL, fontMuted = NULL, fontHeader = NULL;
HBRUSH brushBg = NULL, brushCard = NULL;

int Dpi(HWND h) {
    UINT d = GetDpiForWindow(h);
    return d ? (int)d : 96;
}
int Scale(HWND h, int v) { return MulDiv(v, Dpi(h), 96); }

HFONT MakeFont(HWND h, int pt10, int weight) {
    // pt10 = point size * 10 (e.g. 105 = 10.5pt)
    int height = -MulDiv(pt10, Dpi(h), 720);
    return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void Init(HWND hDlg) {
    if (!fontTitle) {
        fontTitle   = MakeFont(hDlg, 160, FW_SEMIBOLD);
        fontSection = MakeFont(hDlg, 90, FW_SEMIBOLD); // small gray section title
        fontBody    = MakeFont(hDlg, 100, FW_NORMAL);
        fontButton  = MakeFont(hDlg, 100, FW_SEMIBOLD);
        fontMuted   = MakeFont(hDlg, 95,  FW_NORMAL);
        fontHeader  = MakeFont(hDlg, 90,  FW_SEMIBOLD);
        brushBg     = CreateSolidBrush(kBg);
        brushCard   = CreateSolidBrush(kCard);
    }
    // Square window corners (clearMax v1.46 standard; ignored pre-Win11).
    int pref = 1; // DWMWCP_DONOTROUND
    DwmSetWindowAttribute(hDlg, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/,
                          &pref, sizeof(pref));
}

// Paint dialog background + white square cards (border only, no shadow).
// Double-buffered: compose in memory DC, blit once (no flicker/residue).
// Card rects are in dialog units so they track the .rc layout at any DPI.
void PaintCards(HWND hDlg, const RECT* cardsDlu, int count) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hDlg, &ps);
    RECT rc; GetClientRect(hDlg, &rc);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);
    FillRect(mem, &rc, brushBg);
    HPEN pen = CreatePen(PS_SOLID, 1, kLine);
    HPEN oldPen = (HPEN)SelectObject(mem, pen);
    HBRUSH oldBrush = (HBRUSH)SelectObject(mem, brushCard);
    for (int i = 0; i < count; i++) {
        RECT r = cardsDlu[i];
        MapDialogRect(hDlg, &r);
        Rectangle(mem, r.left, r.top, r.right, r.bottom);
    }
    SelectObject(mem, oldBrush);
    SelectObject(mem, oldPen);
    DeleteObject(pen);
    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hDlg, &ps);
}

bool IsPrimary(int id) {
    return id == IDC_BTN_HIDE_ALL || id == IDOK;
}

std::map<HWND, bool> g_hover;

LRESULT CALLBACK ButtonSubclass(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                UINT_PTR, DWORD_PTR) {
    if (msg == WM_MOUSEMOVE) {
        if (!g_hover[h]) {
            g_hover[h] = true;
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
            InvalidateRect(h, NULL, FALSE);
        }
    } else if (msg == WM_MOUSELEAVE) {
        g_hover[h] = false;
        InvalidateRect(h, NULL, FALSE);
    } else if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
               msg == WM_SETFOCUS || msg == WM_KILLFOCUS ||
               msg == WM_ENABLE) {
        LRESULT r = DefSubclassProc(h, msg, wp, lp);
        InvalidateRect(h, NULL, FALSE);
        return r;
    } else if (msg == WM_DESTROY) {
        g_hover.erase(h);
    }
    return DefSubclassProc(h, msg, wp, lp);
}

void DrawButton(const DRAWITEMSTRUCT* dis) {
    HWND h = dis->hwndItem;
    RECT rc = dis->rcItem;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool focused = (dis->itemState & ODS_FOCUS) != 0;
    bool hover = g_hover[h];
    bool primary = IsPrimary((int)dis->CtlID);

    // Double-buffer the whole button so hover/press never flickers.
    HDC mem = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, rc.right, rc.bottom);
    HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);
    FillRect(mem, &rc, brushCard);

    COLORREF fill, border, fg;
    if (primary) {
        fill = disabled ? RGB(165, 190, 235)
             : pressed ? RGB(32, 96, 212)
             : hover   ? RGB(48, 120, 242) : RGB(45, 117, 240);
        border = fill;
        fg = RGB(255, 255, 255);
    } else {
        fill = disabled ? kHeaderBg
             : pressed ? RGB(233, 235, 239)
             : hover   ? kHeaderBg : kCard;
        border = (focused || hover) ? RGB(147, 197, 253) : kLine;
        fg = disabled ? kMuted : kInk;
    }
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, focused ? 2 : 1, border);
    HBRUSH oldBr = (HBRUSH)SelectObject(mem, br);
    HPEN oldPen = (HPEN)SelectObject(mem, pen);
    Rectangle(mem, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(mem, oldBr);
    SelectObject(mem, oldPen);
    DeleteObject(br);
    DeleteObject(pen);

    WCHAR text[128] = { 0 };
    GetWindowTextW(h, text, ARRAYSIZE(text));
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, fg);
    HFONT old = (HFONT)SelectObject(mem, fontButton);
    DrawTextW(mem, text, -1, &rc,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(mem, old);
    BitBlt(dis->hDC, rc.left, rc.top, rc.right - rc.left,
           rc.bottom - rc.top, mem, rc.left, rc.top, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// Blue square checkbox: native AUTOCHECKBOX behavior/state, custom paint
// only (square box, blue fill + white check when checked, no rounding).
LRESULT CALLBACK CheckboxSubclass(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                  UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);
        FillRect(mem, &rc, brushBg);
        LRESULT state = SendMessage(h, BM_GETCHECK, 0, 0);
        bool checked = state == BST_CHECKED || state == BST_INDETERMINATE;
        bool enabled = IsWindowEnabled(h) != FALSE;
        int box = Scale(h, 16);
        int by = (rc.bottom - box) / 2;
        RECT brc = { 0, by, box, by + box };
        COLORREF fill = checked ? (enabled ? kAccent : RGB(165, 190, 235))
                                : kCard;
        COLORREF border = checked ? fill : RGB(156, 163, 175);
        HBRUSH br = CreateSolidBrush(fill);
        HPEN pen = CreatePen(PS_SOLID, 1, border);
        HBRUSH oldBr = (HBRUSH)SelectObject(mem, br);
        HPEN oldPen = (HPEN)SelectObject(mem, pen);
        Rectangle(mem, brc.left, brc.top, brc.right, brc.bottom);
        SelectObject(mem, oldBr);
        SelectObject(mem, oldPen);
        DeleteObject(br);
        DeleteObject(pen);
        if (checked) {
            // Check mark: Windows glyph (Segoe MDL2 Assets
            // CheckMark U+E73E), not a hand-drawn polyline.
            HFONT glyphFont = CreateFontW(-box, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                          DEFAULT_PITCH | FF_DONTCARE,
                                          L"Segoe MDL2 Assets");
            if (glyphFont) {
                HGDIOBJ oldFont = SelectObject(mem, glyphFont);
                int oldBk = SetBkMode(mem, TRANSPARENT);
                COLORREF oldColor = SetTextColor(mem, RGB(255, 255, 255));
                const wchar_t* glyph = state == BST_CHECKED ? L"\uE73E" : L"\uE73C";
                RECT glyphRc = brc;
                DrawTextW(mem, glyph, 1, &glyphRc,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SetTextColor(mem, oldColor);
                SetBkMode(mem, oldBk);
                SelectObject(mem, oldFont);
                DeleteObject(glyphFont);
            }
        }
        WCHAR text[128] = { 0 };
        GetWindowTextW(h, text, ARRAYSIZE(text));
        RECT tr = rc;
        tr.left = box + Scale(h, 6);
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, enabled ? kInk : kMuted);
        HFONT old = (HFONT)SelectObject(mem, fontBody);
        DrawTextW(mem, text, -1, &tr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, old);
        if (GetFocus() == h) {
            RECT fr = rc;
            fr.left = box + Scale(h, 4);
            DrawFocusRect(mem, &fr);
        }
        BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    LRESULT r = DefSubclassProc(h, msg, wp, lp);
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
        msg == WM_KEYDOWN || msg == WM_KEYUP ||
        msg == WM_SETFOCUS || msg == WM_KILLFOCUS ||
        msg == WM_ENABLE || msg == BM_SETCHECK) {
        InvalidateRect(h, NULL, FALSE);
    }
    return r;
}


// ListView header paint. NM_CUSTOMDRAW for SysHeader32 is sent to the
// ListView (its parent), not to the dialog, so dialog WM_NOTIFY never
// sees it and the header stayed native white (pixel check: #F4F5F7 = 0).
// Paint the header directly instead: #F4F5F7 fill, muted semibold text,
// light separators, double-buffered. Resize/drag still go to the
// default proc, so column behavior is unchanged.
LRESULT CALLBACK HeaderSubclass(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);
        HBRUSH bg = CreateSolidBrush(kHeaderBg);
        FillRect(mem, &rc, bg);
        DeleteObject(bg);
        HPEN pen = CreatePen(PS_SOLID, 1, kLine);
        HPEN oldPen = (HPEN)SelectObject(mem, pen);
        HFONT oldFont = (HFONT)SelectObject(mem, fontHeader);
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, kMuted);
        int count = Header_GetItemCount(h);
        for (int i = 0; i < count; i++) {
            RECT ir;
            if (!Header_GetItemRect(h, i, &ir)) continue;
            WCHAR text[128] = { 0 };
            HDITEM hdi = { 0 };
            hdi.mask = HDI_TEXT;
            hdi.pszText = text;
            hdi.cchTextMax = ARRAYSIZE(text);
            Header_GetItem(h, i, &hdi);
            RECT tr = ir;
            tr.left += Scale(h, 8);
            DrawTextW(mem, text, -1, &tr,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
                      DT_END_ELLIPSIS);
            MoveToEx(mem, ir.right - 1, ir.top, NULL);
            LineTo(mem, ir.right - 1, ir.bottom);
        }
        MoveToEx(mem, rc.left, rc.bottom - 1, NULL);
        LineTo(mem, rc.right, rc.bottom - 1);
        SelectObject(mem, oldFont);
        SelectObject(mem, oldPen);
        DeleteObject(pen);
        BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    LRESULT r = DefSubclassProc(h, msg, wp, lp);
    if (msg == WM_SIZE || msg == HDM_SETITEMW || msg == HDM_LAYOUT) {
        InvalidateRect(h, NULL, FALSE);
    }
    return r;
}

// Vertically center edit text. A single-line EDIT ignores the
// EM_SETRECT top, so the filter box is ES_MULTILINE (see .rc) and the
// text rect top is offset by (client height - line height) / 2.
void CenterEditText(HWND h) {
    RECT rc; GetClientRect(h, &rc);
    HDC hdc = GetDC(h);
    HFONT old = (HFONT)SelectObject(hdc, fontBody);
    TEXTMETRICW tm = { 0 };
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, old);
    ReleaseDC(h, hdc);
    int top = (rc.bottom - tm.tmHeight) / 2;
    if (top < 0) top = 0;
    RECT tr = { Scale(h, 4), top, rc.right - Scale(h, 4), rc.bottom };
    SendMessage(h, EM_SETRECT, TRUE, (LPARAM)&tr);
}

LRESULT CALLBACK EditSubclass(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                              UINT_PTR, DWORD_PTR) {
    if (msg == WM_CHAR && (wp == L'\r' || wp == L'\n')) {
        return 0; // filter is one line; never insert a newline
    }
    LRESULT r = DefSubclassProc(h, msg, wp, lp);
    if (msg == WM_SIZE) CenterEditText(h);
    return r;
}

BOOL CALLBACK ApplyChild(HWND h, LPARAM) {
    WCHAR cls[64] = { 0 };
    GetClassNameW(h, cls, ARRAYSIZE(cls));
    int id = GetDlgCtrlID(h);
    if (_wcsicmp(cls, L"Button") == 0) {
        LONG style = GetWindowLong(h, GWL_STYLE);
        if (style & BS_OWNERDRAW) {
            SetWindowSubclass(h, ButtonSubclass, 1, 0);
            SendMessage(h, WM_SETFONT, (WPARAM)fontButton, TRUE);
        } else { // checkbox: blue square custom paint, native behavior
            SetWindowSubclass(h, CheckboxSubclass, 2, 0);
            SendMessage(h, WM_SETFONT, (WPARAM)fontBody, TRUE);
        }
    } else if (_wcsicmp(cls, L"Static") == 0) {
        HFONT f = fontBody;
        if (id == IDC_LBL_TITLE) f = fontTitle;
        else if (id == IDC_LBL_SECTION || id == IDC_LBL_SECTION2 || id == IDC_LBL_SECTION3) f = fontSection;
        else if (id == IDC_LBL_SUBTITLE || id == IDC_LBL_MUTED_BG ||
                 id == IDC_LBL_MUTED_CARD || id == IDC_LBL_MUTED_CARD2 || id == IDC_STATIC_STATUS) f = fontMuted;
        SendMessage(h, WM_SETFONT, (WPARAM)f, TRUE);
    } else if (_wcsicmp(cls, L"SysListView32") == 0) {
        SendMessage(h, WM_SETFONT, (WPARAM)fontBody, TRUE);
        ListView_SetBkColor(h, kCard);
        ListView_SetTextBkColor(h, kCard);
        ListView_SetTextColor(h, kInk);
        HWND hdr = ListView_GetHeader(h);
        if (hdr) {
            SendMessage(hdr, WM_SETFONT, (WPARAM)fontHeader, TRUE);
            LONG hs = GetWindowLong(hdr, GWL_STYLE);
            SetWindowLong(hdr, GWL_STYLE, hs & ~HDS_HOTTRACK & ~HDS_BUTTONS);
            SetWindowSubclass(hdr, HeaderSubclass, 3, 0);
        }
    } else if (_wcsicmp(cls, L"Edit") == 0) {
        SendMessage(h, WM_SETFONT, (WPARAM)fontBody, TRUE);
        SetWindowSubclass(h, EditSubclass, 4, 0);
        CenterEditText(h);
    }
    return TRUE;
}

void Apply(HWND hDlg) {
    Init(hDlg);
    EnumChildWindows(hDlg, ApplyChild, 0);
}

// Shared WM_CTLCOLOR* handling. Returns TRUE if handled.
bool CtlColor(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp, INT_PTR& result) {
    HDC hdc = (HDC)wp;
    HWND h = (HWND)lp;
    int id = GetDlgCtrlID(h);
    if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
        bool onCard = (id == IDC_LBL_SECTION || id == IDC_LBL_SECTION2 ||
                       id == IDC_LBL_SECTION3 || id == IDC_LBL_MUTED_CARD ||
                       id == IDC_LBL_MUTED_CARD2 || id == IDC_STATIC ||
                       id == IDC_ICON_CARD);
        bool muted = (id == IDC_LBL_SECTION || id == IDC_LBL_SECTION2 ||
                      id == IDC_LBL_SECTION3 ||
                      id == IDC_LBL_SUBTITLE || id == IDC_LBL_MUTED_BG ||
                      id == IDC_LBL_MUTED_CARD || id == IDC_LBL_MUTED_CARD2 ||
                      id == IDC_STATIC_STATUS);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, muted ? kMuted : kInk);
        result = (INT_PTR)(onCard ? brushCard : brushBg);
        return true;
    }
    if (msg == WM_CTLCOLOREDIT) {
        SetTextColor(hdc, kInk);
        SetBkColor(hdc, kCard);
        result = (INT_PTR)brushCard;
        return true;
    }
    if (msg == WM_ERASEBKGND) {
        RECT rc; GetClientRect(hDlg, &rc);
        FillRect(hdc, &rc, brushBg);
        result = TRUE;
        return true;
    }
    return false;
}

// ListView + header custom draw. Returns TRUE if handled (DWLP_MSGRESULT set).
bool NotifyDraw(HWND hDlg, LPARAM lp) {
    NMHDR* hdr = (NMHDR*)lp;
    if (hdr->code != NM_CUSTOMDRAW) return false;
    WCHAR cls[64] = { 0 };
    GetClassNameW(hdr->hwndFrom, cls, ARRAYSIZE(cls));

    if (_wcsicmp(cls, L"SysHeader32") == 0) {
        NMCUSTOMDRAW* cd = (NMCUSTOMDRAW*)lp;
        if (cd->dwDrawStage == CDDS_PREPAINT) {
            SetWindowLongPtr(hDlg, DWLP_MSGRESULT, CDRF_NOTIFYITEMDRAW);
            return true;
        }
        if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
            RECT rc = cd->rc;
            HBRUSH b = CreateSolidBrush(kHeaderBg);
            FillRect(cd->hdc, &rc, b);
            DeleteObject(b);
            HPEN pen = CreatePen(PS_SOLID, 1, kLine);
            HPEN oldPen = (HPEN)SelectObject(cd->hdc, pen);
            MoveToEx(cd->hdc, rc.left, rc.bottom - 1, NULL);
            LineTo(cd->hdc, rc.right, rc.bottom - 1);
            SelectObject(cd->hdc, oldPen);
            DeleteObject(pen);
            WCHAR text[128] = { 0 };
            HDITEM hdi = { 0 };
            hdi.mask = HDI_TEXT;
            hdi.pszText = text;
            hdi.cchTextMax = ARRAYSIZE(text);
            Header_GetItem(hdr->hwndFrom, (int)cd->dwItemSpec, &hdi);
            RECT tr = rc;
            tr.left += Scale(hDlg, 8);
            SetBkMode(cd->hdc, TRANSPARENT);
            SetTextColor(cd->hdc, kMuted);
            HFONT old = (HFONT)SelectObject(cd->hdc, fontHeader);
            DrawTextW(cd->hdc, text, -1, &tr,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
                      DT_END_ELLIPSIS);
            SelectObject(cd->hdc, old);
            SetWindowLongPtr(hDlg, DWLP_MSGRESULT, CDRF_SKIPDEFAULT);
            return true;
        }
        return false;
    }

    if (_wcsicmp(cls, L"SysListView32") == 0) {
        NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lp;
        DWORD stage = cd->nmcd.dwDrawStage;
        if (stage == CDDS_PREPAINT) {
            SetWindowLongPtr(hDlg, DWLP_MSGRESULT, CDRF_NOTIFYITEMDRAW);
            return true;
        }
        if (stage == CDDS_ITEMPREPAINT) {
            bool sel = ListView_GetItemState(hdr->hwndFrom,
                           (int)cd->nmcd.dwItemSpec, LVIS_SELECTED) != 0;
            cd->clrText = kInk;
            cd->clrTextBk = sel ? kTint
                          : (cd->nmcd.dwItemSpec % 2 ? kRowAlt : kCard);
            SetWindowLongPtr(hDlg, DWLP_MSGRESULT, CDRF_NOTIFYSUBITEMDRAW);
            return true;
        }
        if (stage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
            if (cd->iSubItem == 2) { // Status column (main list only)
                WCHAR text[64] = { 0 };
                ListView_GetItemText(hdr->hwndFrom,
                    (int)cd->nmcd.dwItemSpec, 2, text, ARRAYSIZE(text));
                if (wcscmp(text, L"Hidden") == 0) cd->clrText = kAccent;
                else if (wcscmp(text, L"Visible") == 0) cd->clrText = kGood;
                else if (wcscmp(text, L"Waiting") == 0) cd->clrText = kWarn;
            }
            SetWindowLongPtr(hDlg, DWLP_MSGRESULT, CDRF_DODEFAULT);
            return true;
        }
    }
    return false;
}
} // namespace theme

INT_PTR CALLBACK MainDlgProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK ProcessDlgProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK WindowDlgProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK AboutProc(HWND, UINT, WPARAM, LPARAM);

void InitListView(HWND hListView);
void RefreshListView();
void AddWindowToList(HWND hwnd);
void RemoveSelectedWindow();
void HideSelectedWindow();
void ShowSelectedWindow();
void HideAllWindows();
void ShowAllWindows();
void CreateTrayIcon(HWND hWnd);
void RemoveTrayIcon();
void ShowTrayMenu(HWND hWnd);
void SaveConfig();
void LoadConfig();
bool IsAutoRunEnabled();
void SetAutoRun(bool enable);
std::wstring GetProcessName(DWORD processId);
std::wstring GetConfigPath();
void ForceHideWindow(WindowInfo& wi);
void ForceShowWindow(WindowInfo& wi);
void CALLBACK WatchTimerProc(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime);
void CALLBACK FindWindowTimerProc(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime);
void TryFindPendingWindows();

int APIENTRY wWinMain(_In_ HINSTANCE hInstance,
    _In_opt_ HINSTANCE hPrevInstance,
    _In_ LPWSTR lpCmdLine,
    _In_ int nCmdShow)
{
    // Defense: if an old installer invokes --register/--unregister, exit
    // silently without creating any window or tray icon. This program does
    // not opt in to register calls (easyinstall v1.0.12+, opt-in only), so
    // the installer must not call it at all; this is only a guard.
    if (lpCmdLine) {
        const wchar_t* p = lpCmdLine;
        while (*p) {
            while (*p == L' ' || *p == L'\t') ++p;
            const wchar_t* start = p;
            while (*p && *p != L' ' && *p != L'\t') ++p;
            size_t len = (size_t)(p - start);
            if ((len == 10 && _wcsnicmp(start, L"--register", 10) == 0) ||
                (len == 12 && _wcsnicmp(start, L"--unregister", 12) == 0)) {
                return 0;
            }
        }
    }

    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);
    UNREFERENCED_PARAMETER(nCmdShow);

    g_hInst = hInstance;

    HANDLE hMutex = CreateMutex(NULL, TRUE, L"HideProMutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBox(NULL, L"HidePro is already running.", L"Info", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icex);

    g_hCrossCursor = LoadCursor(NULL, IDC_CROSS);

    LoadConfig();

    g_hMainDlg = CreateDialogParam(hInstance, MAKEINTRESOURCE(IDD_MAINDLG), NULL, MainDlgProc, 0);
    if (!g_hMainDlg) {
        MessageBox(NULL, L"Dialog creation failed", L"Error", MB_OK | MB_ICONERROR);
        return 0;
    }

    CreateTrayIcon(g_hMainDlg);
    ShowWindow(g_hMainDlg, SW_HIDE);

    g_findTimerID = SetTimer(g_hMainDlg, 2, 3000, FindWindowTimerProc);

    TryFindPendingWindows();
    HideAllWindows();

    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessage(g_hMainDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    RemoveTrayIcon();
    SaveConfig();
    CloseHandle(hMutex);

    return (int)msg.wParam;
}

INT_PTR CALLBACK MainDlgProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    {
        INT_PTR r = 0;
        if (theme::CtlColor(hDlg, message, wParam, lParam, r)) return r;
    }
    switch (message)
    {
    case WM_PAINT:
    {
        static const RECT cards[] = {
            { 12, 48, 418, 198 },   // Registered Windows
            { 12, 206, 208, 298 },  // Add Window
            { 216, 206, 418, 298 }, // Manage
        };
        theme::PaintCards(hDlg, cards, ARRAYSIZE(cards));
        return (INT_PTR)TRUE;
    }
    case WM_DRAWITEM:
        theme::DrawButton((DRAWITEMSTRUCT*)lParam);
        return (INT_PTR)TRUE;
    case WM_NOTIFY:
        if (theme::NotifyDraw(hDlg, lParam)) return (INT_PTR)TRUE;
        break;
    case WM_INITDIALOG:
    {
        theme::Apply(hDlg);
        HICON hIcon = LoadIcon(g_hInst, MAKEINTRESOURCE(IDI_HIDEPRO));
        SendMessage(hDlg, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
        SendMessage(hDlg, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);

        g_hListView = GetDlgItem(hDlg, IDC_LIST_WINDOWS);
        InitListView(g_hListView);

        CheckDlgButton(hDlg, IDC_CHK_AUTORUN, IsAutoRunEnabled() ? BST_CHECKED : BST_UNCHECKED);

        RefreshListView();

        return (INT_PTR)TRUE;
    }

    case WM_TRAYICON:
        if (lParam == WM_LBUTTONDBLCLK) {
            ShowWindow(hDlg, SW_SHOW);
            SetForegroundWindow(hDlg);
        }
        else if (lParam == WM_RBUTTONUP) {
            ShowTrayMenu(hDlg);
        }
        return (INT_PTR)TRUE;

    case WM_COMMAND:
    {
        int wmId = LOWORD(wParam);
        switch (wmId)
        {
        case IDC_BTN_ADD_MOUSE:
            g_isCapturing = true;
            SetCapture(hDlg);
            SetCursor(g_hCrossCursor);
            SetDlgItemText(hDlg, IDC_STATIC_STATUS, L"Click window...");
            break;

        case IDC_BTN_ADD_PROCESS:
            DialogBox(g_hInst, MAKEINTRESOURCE(IDD_PROCESSDLG), hDlg, ProcessDlgProc);
            break;

        case IDC_BTN_ADD_TITLE:
            DialogBox(g_hInst, MAKEINTRESOURCE(IDD_WINDOWDLG), hDlg, WindowDlgProc);
            break;

        case IDC_BTN_REMOVE:
            RemoveSelectedWindow();
            break;

        case IDC_BTN_HIDE:
            HideSelectedWindow();
            break;

        case IDC_BTN_SHOW:
            ShowSelectedWindow();
            break;

        case IDC_BTN_HIDE_ALL:
            HideAllWindows();
            break;

        case IDC_BTN_SHOW_ALL:
            ShowAllWindows();
            break;

        case IDC_CHK_AUTORUN:
            SetAutoRun(IsDlgButtonChecked(hDlg, IDC_CHK_AUTORUN) == BST_CHECKED);
            break;

        case IDM_SHOW:
            ShowWindow(hDlg, SW_SHOW);
            SetForegroundWindow(hDlg);
            break;

        case IDM_HIDE_ALL:
            HideAllWindows();
            break;

        case IDM_SHOW_ALL:
            ShowAllWindows();
            break;

        case IDM_AUTORUN:
        {
            bool current = IsAutoRunEnabled();
            SetAutoRun(!current);
            CheckDlgButton(hDlg, IDC_CHK_AUTORUN, !current ? BST_CHECKED : BST_UNCHECKED);
        }
        break;

        case IDM_ABOUT:
            DialogBox(g_hInst, MAKEINTRESOURCE(IDD_ABOUTBOX), hDlg, AboutProc);
            break;

        case IDM_EXIT:
            ShowAllWindows();
            DestroyWindow(hDlg);
            break;

        case IDOK:
            ShowWindow(hDlg, SW_HIDE);
            break;

        case IDCANCEL:
            ShowAllWindows();
            DestroyWindow(hDlg);
            break;
        }
    }
    return (INT_PTR)TRUE;

    case WM_LBUTTONUP:
        if (g_isCapturing) {
            g_isCapturing = false;
            ReleaseCapture();
            SetCursor(LoadCursor(NULL, IDC_ARROW));
            SetDlgItemText(hDlg, IDC_STATIC_STATUS, L"");

            POINT pt;
            GetCursorPos(&pt);
            HWND hwndTarget = WindowFromPoint(pt);

            HWND hwndRoot = GetAncestor(hwndTarget, GA_ROOT);
            if (hwndRoot && hwndRoot != hDlg) {
                AddWindowToList(hwndRoot);
            }
        }
        return (INT_PTR)TRUE;

    case WM_MOUSEMOVE:
        if (g_isCapturing) {
            SetCursor(g_hCrossCursor);
        }
        return (INT_PTR)TRUE;

    case WM_SYSCOMMAND:
        if (wParam == SC_MINIMIZE) {
            ShowWindow(hDlg, SW_HIDE);
            return (INT_PTR)TRUE;
        }
        break;

    case WM_CLOSE:
        ShowWindow(hDlg, SW_HIDE);
        return (INT_PTR)TRUE;

    case WM_DESTROY:
        if (g_timerID != 0) {
            KillTimer(hDlg, g_timerID);
            g_timerID = 0;
        }
        if (g_findTimerID != 0) {
            KillTimer(hDlg, g_findTimerID);
            g_findTimerID = 0;
        }
        SaveConfig();
        PostQuitMessage(0);
        return (INT_PTR)TRUE;
    }
    return (INT_PTR)FALSE;
}

void InitListView(HWND hListView)
{
    ListView_SetExtendedListViewStyle(hListView, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    LVCOLUMN lvc = { 0 };
    lvc.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT;
    lvc.fmt = LVCFMT_LEFT;

    lvc.cx = theme::Scale(hListView, 230);
    lvc.pszText = (LPWSTR)L"Title";
    ListView_InsertColumn(hListView, 0, &lvc);

    lvc.cx = theme::Scale(hListView, 140);
    lvc.pszText = (LPWSTR)L"Process";
    ListView_InsertColumn(hListView, 1, &lvc);

    lvc.cx = theme::Scale(hListView, 90);
    lvc.pszText = (LPWSTR)L"Status";
    ListView_InsertColumn(hListView, 2, &lvc);
}

void RefreshListView()
{
    ListView_DeleteAllItems(g_hListView);

    LVITEM lvi = { 0 };
    lvi.mask = LVIF_TEXT;

    for (size_t i = 0; i < g_windowList.size(); i++) {
        lvi.iItem = (int)i;
        lvi.iSubItem = 0;
        lvi.pszText = (LPWSTR)g_windowList[i].title.c_str();
        ListView_InsertItem(g_hListView, &lvi);

        ListView_SetItemText(g_hListView, (int)i, 1, (LPWSTR)g_windowList[i].processName.c_str());
        
        LPCWSTR status;
        if (g_windowList[i].isPending) {
            status = L"Waiting";
        } else if (g_windowList[i].isHidden) {
            status = L"Hidden";
        } else {
            status = L"Visible";
        }
        ListView_SetItemText(g_hListView, (int)i, 2, (LPWSTR)status);
    }
}

void AddWindowToList(HWND hwnd)
{
    if (!IsWindow(hwnd)) return;

    WCHAR title[256] = { 0 };
    GetWindowText(hwnd, title, 256);
    
    DWORD processId;
    GetWindowThreadProcessId(hwnd, &processId);
    std::wstring procName = GetProcessName(processId);

    for (size_t i = 0; i < g_windowList.size(); i++) {
        if (g_windowList[i].processName == procName && g_windowList[i].title == title) {
            MessageBox(g_hMainDlg, L"Already registered.", L"Info", MB_OK | MB_ICONINFORMATION);
            return;
        }
    }

    WindowInfo wi;
    memset(&wi, 0, sizeof(wi));
    wi.hwnd = hwnd;
    wi.processId = processId;
    wi.title = title;
    wi.processName = procName;
    wi.isHidden = false;
    wi.isPending = false;
    wi.hideMethod = HIDE_COMBINED;

    GetWindowRect(hwnd, &wi.originalRect);
    wi.originalStyle = GetWindowLong(hwnd, GWL_STYLE);
    wi.originalExStyle = GetWindowLong(hwnd, GWL_EXSTYLE);
    wi.originalAlpha = 255;

    g_windowList.push_back(wi);
    RefreshListView();
    SaveConfig();
}

void RemoveSelectedWindow()
{
    int sel = ListView_GetNextItem(g_hListView, -1, LVNI_SELECTED);
    if (sel >= 0 && sel < (int)g_windowList.size()) {
        if (!g_windowList[sel].isPending && g_windowList[sel].isHidden && IsWindow(g_windowList[sel].hwnd)) {
            ForceShowWindow(g_windowList[sel]);
        }
        g_windowList.erase(g_windowList.begin() + sel);
        RefreshListView();
        SaveConfig();
    }
}

void ForceHideWindow(WindowInfo& wi)
{
    if (wi.isPending || !IsWindow(wi.hwnd)) return;

    GetWindowRect(wi.hwnd, &wi.originalRect);
    wi.originalStyle = GetWindowLong(wi.hwnd, GWL_STYLE);
    wi.originalExStyle = GetWindowLong(wi.hwnd, GWL_EXSTYLE);

    BYTE alpha = 255;
    DWORD flags = 0;
    if (GetLayeredWindowAttributes(wi.hwnd, NULL, &alpha, &flags)) {
        wi.originalAlpha = alpha;
    }
    else {
        wi.originalAlpha = 255;
    }

    wi.hideMethod = g_currentHideMethod;

    ShowWindow(wi.hwnd, SW_HIDE);
    SetWindowPos(wi.hwnd, NULL, 0, 0, 0, 0,
        SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(wi.hwnd, NULL, -32000, -32000, 0, 0,
        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowLong(wi.hwnd, GWL_EXSTYLE, GetWindowLong(wi.hwnd, GWL_EXSTYLE) | WS_EX_LAYERED);
    SetLayeredWindowAttributes(wi.hwnd, 0, 0, LWA_ALPHA);
    SetWindowLong(wi.hwnd, GWL_STYLE, GetWindowLong(wi.hwnd, GWL_STYLE) & ~WS_VISIBLE);
    SetWindowPos(wi.hwnd, NULL, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);

    wi.isHidden = true;
}

void ForceShowWindow(WindowInfo& wi)
{
    if (wi.isPending || !IsWindow(wi.hwnd)) return;

    SetWindowLong(wi.hwnd, GWL_STYLE, wi.originalStyle);
    SetWindowLong(wi.hwnd, GWL_EXSTYLE, wi.originalExStyle);

    SetWindowPos(wi.hwnd, NULL,
        wi.originalRect.left, wi.originalRect.top,
        wi.originalRect.right - wi.originalRect.left,
        wi.originalRect.bottom - wi.originalRect.top,
        SWP_NOZORDER | SWP_FRAMECHANGED);

    if (wi.originalExStyle & WS_EX_LAYERED) {
        SetLayeredWindowAttributes(wi.hwnd, 0, wi.originalAlpha, LWA_ALPHA);
    }

    ShowWindow(wi.hwnd, SW_SHOW);
    SetWindowPos(wi.hwnd, NULL, 0, 0, 0, 0,
        SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);

    wi.isHidden = false;
}

struct FindWindowData {
    std::wstring processName;
    std::wstring title;
    HWND foundHwnd;
};

BOOL CALLBACK FindWindowByInfoCallback(HWND hwnd, LPARAM lParam)
{
    FindWindowData* data = (FindWindowData*)lParam;

    WCHAR title[256] = { 0 };
    GetWindowText(hwnd, title, 256);
    if (wcslen(title) == 0) return TRUE;

    DWORD processId;
    GetWindowThreadProcessId(hwnd, &processId);
    std::wstring procName = GetProcessName(processId);

    if (procName == data->processName && std::wstring(title) == data->title) {
        data->foundHwnd = hwnd;
        return FALSE;
    }
    return TRUE;
}

void TryFindPendingWindows()
{
    bool found = false;
    
    for (size_t i = 0; i < g_windowList.size(); i++) {
        if (g_windowList[i].isPending) {
            FindWindowData data;
            data.processName = g_windowList[i].processName;
            data.title = g_windowList[i].title;
            data.foundHwnd = NULL;
            EnumWindows(FindWindowByInfoCallback, (LPARAM)&data);

            if (data.foundHwnd) {
                g_windowList[i].hwnd = data.foundHwnd;
                g_windowList[i].isPending = false;
                GetWindowThreadProcessId(data.foundHwnd, &g_windowList[i].processId);
                GetWindowRect(data.foundHwnd, &g_windowList[i].originalRect);
                g_windowList[i].originalStyle = GetWindowLong(data.foundHwnd, GWL_STYLE);
                g_windowList[i].originalExStyle = GetWindowLong(data.foundHwnd, GWL_EXSTYLE);
                g_windowList[i].originalAlpha = 255;
                
                ForceHideWindow(g_windowList[i]);
                found = true;
            }
        }
    }
    
    if (found) {
        RefreshListView();
    }
}

void CALLBACK FindWindowTimerProc(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(uMsg);
    UNREFERENCED_PARAMETER(idEvent);
    UNREFERENCED_PARAMETER(dwTime);

    TryFindPendingWindows();
}

void CALLBACK WatchTimerProc(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(uMsg);
    UNREFERENCED_PARAMETER(idEvent);
    UNREFERENCED_PARAMETER(dwTime);

    for (size_t i = 0; i < g_windowList.size(); i++) {
        if (!g_windowList[i].isPending && g_windowList[i].isHidden && IsWindow(g_windowList[i].hwnd)) {
            if (IsWindowVisible(g_windowList[i].hwnd)) {
                ForceHideWindow(g_windowList[i]);
            }
        }
    }
}

void HideSelectedWindow()
{
    int sel = ListView_GetNextItem(g_hListView, -1, LVNI_SELECTED);
    if (sel >= 0 && sel < (int)g_windowList.size()) {
        if (!g_windowList[sel].isPending && IsWindow(g_windowList[sel].hwnd)) {
            ForceHideWindow(g_windowList[sel]);
            RefreshListView();
        }
    }
}

void ShowSelectedWindow()
{
    int sel = ListView_GetNextItem(g_hListView, -1, LVNI_SELECTED);
    if (sel >= 0 && sel < (int)g_windowList.size()) {
        if (!g_windowList[sel].isPending && IsWindow(g_windowList[sel].hwnd)) {
            ForceShowWindow(g_windowList[sel]);
            RefreshListView();
        }
    }
}

void HideAllWindows()
{
    for (size_t i = 0; i < g_windowList.size(); i++) {
        if (!g_windowList[i].isPending && IsWindow(g_windowList[i].hwnd)) {
            ForceHideWindow(g_windowList[i]);
        }
    }
    RefreshListView();

    if (g_timerID == 0 && g_hMainDlg) {
        g_timerID = SetTimer(g_hMainDlg, 1, 500, WatchTimerProc);
    }
}

void ShowAllWindows()
{
    if (g_timerID != 0 && g_hMainDlg) {
        KillTimer(g_hMainDlg, g_timerID);
        g_timerID = 0;
    }

    for (size_t i = 0; i < g_windowList.size(); i++) {
        if (!g_windowList[i].isPending && IsWindow(g_windowList[i].hwnd)) {
            ForceShowWindow(g_windowList[i]);
        }
    }
    RefreshListView();
}

void CreateTrayIcon(HWND hWnd)
{
    g_nid.cbSize = sizeof(NOTIFYICONDATA);
    g_nid.hWnd = hWnd;
    g_nid.uID = ID_TRAYICON;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIcon(g_hInst, MAKEINTRESOURCE(IDI_HIDEPRO));
    StringCchCopy(g_nid.szTip, ARRAYSIZE(g_nid.szTip), L"HidePro");
    Shell_NotifyIcon(NIM_ADD, &g_nid);
}

void RemoveTrayIcon()
{
    Shell_NotifyIcon(NIM_DELETE, &g_nid);
}

void ShowTrayMenu(HWND hWnd)
{
    POINT pt;
    GetCursorPos(&pt);

    HMENU hMenu = CreatePopupMenu();
    AppendMenu(hMenu, MF_STRING, IDM_SHOW, L"Open");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenu(hMenu, MF_STRING, IDM_HIDE_ALL, L"Hide All");
    AppendMenu(hMenu, MF_STRING, IDM_SHOW_ALL, L"Show All");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenu(hMenu, MF_STRING | (IsAutoRunEnabled() ? MF_CHECKED : 0), IDM_AUTORUN, L"Auto Start");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenu(hMenu, MF_STRING, IDM_EXIT, L"Exit");

    SetForegroundWindow(hWnd);
    TrackPopupMenu(hMenu, TPM_RIGHTALIGN | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hWnd, NULL);
    DestroyMenu(hMenu);
}

std::wstring GetProcessName(DWORD processId)
{
    std::wstring name = L"Unknown";
    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (hProcess) {
        WCHAR path[MAX_PATH] = { 0 };
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageName(hProcess, 0, path, &size)) {
            WCHAR* fileName = wcsrchr(path, L'\\');
            if (fileName) {
                name = fileName + 1;
            }
        }
        CloseHandle(hProcess);
    }
    return name;
}

std::wstring GetConfigPath()
{
    WCHAR path[MAX_PATH];
    GetModuleFileName(NULL, path, MAX_PATH);
    WCHAR* lastSlash = wcsrchr(path, L'\\');
    if (lastSlash) {
        *(lastSlash + 1) = L'\0';
    }
    wcscat_s(path, CONFIG_FILE);
    return path;
}

void SaveConfig()
{
    std::wstring configPath = GetConfigPath();
    FILE* fp = nullptr;
    _wfopen_s(&fp, configPath.c_str(), L"w,ccs=UTF-8");
    if (!fp) return;

    for (size_t i = 0; i < g_windowList.size(); i++) {
        fwprintf(fp, L"%s|%s\n", g_windowList[i].processName.c_str(), g_windowList[i].title.c_str());
    }
    fclose(fp);
}

void LoadConfig()
{
    std::wstring configPath = GetConfigPath();
    FILE* fp = nullptr;
    _wfopen_s(&fp, configPath.c_str(), L"r,ccs=UTF-8");
    if (!fp) return;

    WCHAR line[512];
    while (fgetws(line, 512, fp)) {
        size_t len = wcslen(line);
        if (len > 0 && line[len - 1] == L'\n') line[len - 1] = L'\0';
        len = wcslen(line);
        if (len > 0 && line[len - 1] == L'\r') line[len - 1] = L'\0';
        
        if (wcslen(line) == 0) continue;

        WCHAR* sep = wcschr(line, L'|');
        if (sep) {
            *sep = L'\0';
            std::wstring processName = line;
            std::wstring title = sep + 1;

            if (processName.empty() || title.empty()) continue;

            WindowInfo wi;
            memset(&wi, 0, sizeof(wi));
            wi.hwnd = NULL;
            wi.processId = 0;
            wi.title = title;
            wi.processName = processName;
            wi.isHidden = false;
            wi.isPending = true;
            wi.hideMethod = HIDE_COMBINED;
            wi.originalAlpha = 255;
            
            g_windowList.push_back(wi);
        }
    }
    fclose(fp);
}

bool IsAutoRunEnabled()
{
    bool result = false;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return false;

    ITaskService* pService = NULL;
    hr = CoCreateInstance(CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER,
        IID_ITaskService, (void**)&pService);

    if (SUCCEEDED(hr)) {
        hr = pService->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t());
        if (SUCCEEDED(hr)) {
            ITaskFolder* pFolder = NULL;
            hr = pService->GetFolder(_bstr_t(L"\\"), &pFolder);
            if (SUCCEEDED(hr)) {
                IRegisteredTask* pTask = NULL;
                hr = pFolder->GetTask(_bstr_t(L"HidePro"), &pTask);
                if (SUCCEEDED(hr)) {
                    result = true;
                    pTask->Release();
                }
                pFolder->Release();
            }
        }
        pService->Release();
    }
    CoUninitialize();
    return result;
}

void SetAutoRun(bool enable)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return;

    ITaskService* pService = NULL;
    hr = CoCreateInstance(CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER,
        IID_ITaskService, (void**)&pService);

    if (FAILED(hr)) {
        CoUninitialize();
        return;
    }

    hr = pService->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t());
    if (FAILED(hr)) {
        pService->Release();
        CoUninitialize();
        return;
    }

    ITaskFolder* pFolder = NULL;
    hr = pService->GetFolder(_bstr_t(L"\\"), &pFolder);
    if (FAILED(hr)) {
        pService->Release();
        CoUninitialize();
        return;
    }

    if (enable) {
        pFolder->DeleteTask(_bstr_t(L"HidePro"), 0);

        ITaskDefinition* pTask = NULL;
        hr = pService->NewTask(0, &pTask);
        if (SUCCEEDED(hr)) {
            IRegistrationInfo* pRegInfo = NULL;
            hr = pTask->get_RegistrationInfo(&pRegInfo);
            if (SUCCEEDED(hr)) {
                pRegInfo->put_Author(_bstr_t(L"HidePro"));
                pRegInfo->put_Description(_bstr_t(L"HidePro Window Hider"));
                pRegInfo->Release();
            }

            IPrincipal* pPrincipal = NULL;
            hr = pTask->get_Principal(&pPrincipal);
            if (SUCCEEDED(hr)) {
                pPrincipal->put_RunLevel(TASK_RUNLEVEL_HIGHEST);
                pPrincipal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN);
                pPrincipal->Release();
            }

            ITriggerCollection* pTriggers = NULL;
            hr = pTask->get_Triggers(&pTriggers);
            if (SUCCEEDED(hr)) {
                ITrigger* pTrigger = NULL;
                hr = pTriggers->Create(TASK_TRIGGER_LOGON, &pTrigger);
                if (SUCCEEDED(hr)) {
                    ILogonTrigger* pLogonTrigger = NULL;
                    hr = pTrigger->QueryInterface(IID_ILogonTrigger, (void**)&pLogonTrigger);
                    if (SUCCEEDED(hr)) {
                        pLogonTrigger->put_Id(_bstr_t(L"LogonTriggerId"));
                        pLogonTrigger->put_Delay(_bstr_t(L"PT10S"));
                        pLogonTrigger->Release();
                    }
                    pTrigger->Release();
                }
                pTriggers->Release();
            }

            IActionCollection* pActions = NULL;
            hr = pTask->get_Actions(&pActions);
            if (SUCCEEDED(hr)) {
                IAction* pAction = NULL;
                hr = pActions->Create(TASK_ACTION_EXEC, &pAction);
                if (SUCCEEDED(hr)) {
                    IExecAction* pExecAction = NULL;
                    hr = pAction->QueryInterface(IID_IExecAction, (void**)&pExecAction);
                    if (SUCCEEDED(hr)) {
                        WCHAR path[MAX_PATH];
                        GetModuleFileName(NULL, path, MAX_PATH);
                        pExecAction->put_Path(_bstr_t(path));
                        pExecAction->Release();
                    }
                    pAction->Release();
                }
                pActions->Release();
            }

            ITaskSettings* pSettings = NULL;
            hr = pTask->get_Settings(&pSettings);
            if (SUCCEEDED(hr)) {
                pSettings->put_StartWhenAvailable(VARIANT_TRUE);
                pSettings->put_DisallowStartIfOnBatteries(VARIANT_FALSE);
                pSettings->put_StopIfGoingOnBatteries(VARIANT_FALSE);
                pSettings->put_ExecutionTimeLimit(_bstr_t(L"PT0S"));
                pSettings->Release();
            }

            IRegisteredTask* pRegisteredTask = NULL;
            hr = pFolder->RegisterTaskDefinition(
                _bstr_t(L"HidePro"),
                pTask,
                TASK_CREATE_OR_UPDATE,
                _variant_t(),
                _variant_t(),
                TASK_LOGON_INTERACTIVE_TOKEN,
                _variant_t(L""),
                &pRegisteredTask);

            if (SUCCEEDED(hr)) {
                pRegisteredTask->Release();
            }
            pTask->Release();
        }
    }
    else {
        pFolder->DeleteTask(_bstr_t(L"HidePro"), 0);
    }

    pFolder->Release();
    pService->Release();
    CoUninitialize();
}

struct ProcessWindowInfo {
    HWND hwnd;
    std::wstring title;
    std::wstring processName;
    DWORD processId;
};

std::vector<ProcessWindowInfo> g_processWindows;

BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);

    if (!IsWindowVisible(hwnd)) return TRUE;

    WCHAR title[256] = { 0 };
    GetWindowText(hwnd, title, 256);
    if (wcslen(title) == 0) return TRUE;

    if (hwnd == g_hMainDlg) return TRUE;

    DWORD processId;
    GetWindowThreadProcessId(hwnd, &processId);

    ProcessWindowInfo pwi;
    pwi.hwnd = hwnd;
    pwi.title = title;
    pwi.processId = processId;
    pwi.processName = GetProcessName(processId);

    g_processWindows.push_back(pwi);
    return TRUE;
}

INT_PTR CALLBACK ProcessDlgProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    static HWND hListView = NULL;
    {
        INT_PTR r = 0;
        if (theme::CtlColor(hDlg, message, wParam, lParam, r)) return r;
    }
    switch (message)
    {
    case WM_PAINT:
    {
        static const RECT cards[] = { { 12, 28, 368, 266 } };
        theme::PaintCards(hDlg, cards, ARRAYSIZE(cards));
        return (INT_PTR)TRUE;
    }
    case WM_DRAWITEM:
        theme::DrawButton((DRAWITEMSTRUCT*)lParam);
        return (INT_PTR)TRUE;
    case WM_INITDIALOG:
    {
        theme::Apply(hDlg);
        hListView = GetDlgItem(hDlg, IDC_LIST_PROCESS);
        ListView_SetExtendedListViewStyle(hListView, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

        LVCOLUMN lvc = { 0 };
        lvc.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT;
        lvc.fmt = LVCFMT_LEFT;

        lvc.cx = theme::Scale(hListView, 240);
        lvc.pszText = (LPWSTR)L"Title";
        ListView_InsertColumn(hListView, 0, &lvc);

        lvc.cx = theme::Scale(hListView, 150);
        lvc.pszText = (LPWSTR)L"Process";
        ListView_InsertColumn(hListView, 1, &lvc);

        SendMessage(hDlg, WM_COMMAND, IDC_BTN_REFRESH, 0);
        return (INT_PTR)TRUE;
    }

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_BTN_REFRESH:
        {
            ListView_DeleteAllItems(hListView);
            g_processWindows.clear();
            EnumWindows(EnumWindowsProc, 0);

            LVITEM lvi = { 0 };
            lvi.mask = LVIF_TEXT;

            for (size_t i = 0; i < g_processWindows.size(); i++) {
                lvi.iItem = (int)i;
                lvi.iSubItem = 0;
                lvi.pszText = (LPWSTR)g_processWindows[i].title.c_str();
                ListView_InsertItem(hListView, &lvi);
                ListView_SetItemText(hListView, (int)i, 1, (LPWSTR)g_processWindows[i].processName.c_str());
            }
        }
        break;

        case IDOK:
        {
            int sel = ListView_GetNextItem(hListView, -1, LVNI_SELECTED);
            if (sel >= 0 && sel < (int)g_processWindows.size()) {
                AddWindowToList(g_processWindows[sel].hwnd);
            }
            EndDialog(hDlg, IDOK);
        }
        break;

        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            break;
        }
        return (INT_PTR)TRUE;

    case WM_NOTIFY:
        if (theme::NotifyDraw(hDlg, lParam)) return (INT_PTR)TRUE;
        if (((LPNMHDR)lParam)->code == NM_DBLCLK && ((LPNMHDR)lParam)->idFrom == IDC_LIST_PROCESS) {
            SendMessage(hDlg, WM_COMMAND, IDOK, 0);
        }
        return (INT_PTR)TRUE;
    }
    return (INT_PTR)FALSE;
}

std::vector<ProcessWindowInfo> g_allWindows;

BOOL CALLBACK EnumAllWindowsProc(HWND hwnd, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);

    WCHAR title[256] = { 0 };
    GetWindowText(hwnd, title, 256);
    if (wcslen(title) == 0) return TRUE;

    if (hwnd == g_hMainDlg) return TRUE;

    DWORD processId;
    GetWindowThreadProcessId(hwnd, &processId);

    ProcessWindowInfo pwi;
    pwi.hwnd = hwnd;
    pwi.title = title;
    pwi.processId = processId;
    pwi.processName = GetProcessName(processId);

    g_allWindows.push_back(pwi);
    return TRUE;
}

INT_PTR CALLBACK WindowDlgProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    static HWND hListView = NULL;
    static HWND hEdit = NULL;
    {
        INT_PTR r = 0;
        if (theme::CtlColor(hDlg, message, wParam, lParam, r)) return r;
    }
    switch (message)
    {
    case WM_PAINT:
    {
        static const RECT cards[] = { { 12, 54, 388, 280 } };
        theme::PaintCards(hDlg, cards, ARRAYSIZE(cards));
        return (INT_PTR)TRUE;
    }
    case WM_DRAWITEM:
        theme::DrawButton((DRAWITEMSTRUCT*)lParam);
        return (INT_PTR)TRUE;
    case WM_INITDIALOG:
    {
        theme::Apply(hDlg);
        hListView = GetDlgItem(hDlg, IDC_LIST_ALLWINDOWS);
        hEdit = GetDlgItem(hDlg, IDC_EDIT_FILTER);

        ListView_SetExtendedListViewStyle(hListView, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

        LVCOLUMN lvc = { 0 };
        lvc.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT;
        lvc.fmt = LVCFMT_LEFT;

        lvc.cx = theme::Scale(hListView, 260);
        lvc.pszText = (LPWSTR)L"Title";
        ListView_InsertColumn(hListView, 0, &lvc);

        lvc.cx = theme::Scale(hListView, 150);
        lvc.pszText = (LPWSTR)L"Process";
        ListView_InsertColumn(hListView, 1, &lvc);

        SendMessage(hDlg, WM_COMMAND, IDC_BTN_FILTER, 0);
        return (INT_PTR)TRUE;
    }

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_BTN_FILTER:
        {
            WCHAR filter[256] = { 0 };
            GetWindowText(hEdit, filter, 256);
            std::wstring filterStr = filter;
            std::transform(filterStr.begin(), filterStr.end(), filterStr.begin(), ::towlower);

            ListView_DeleteAllItems(hListView);
            g_allWindows.clear();
            EnumWindows(EnumAllWindowsProc, 0);

            LVITEM lvi = { 0 };
            lvi.mask = LVIF_TEXT | LVIF_PARAM;
            int itemIndex = 0;

            for (size_t i = 0; i < g_allWindows.size(); i++) {
                if (!filterStr.empty()) {
                    std::wstring titleLower = g_allWindows[i].title;
                    std::transform(titleLower.begin(), titleLower.end(), titleLower.begin(), ::towlower);
                    std::wstring procLower = g_allWindows[i].processName;
                    std::transform(procLower.begin(), procLower.end(), procLower.begin(), ::towlower);

                    if (titleLower.find(filterStr) == std::wstring::npos &&
                        procLower.find(filterStr) == std::wstring::npos) {
                        continue;
                    }
                }

                lvi.iItem = itemIndex;
                lvi.iSubItem = 0;
                lvi.pszText = (LPWSTR)g_allWindows[i].title.c_str();
                lvi.lParam = (LPARAM)i;
                ListView_InsertItem(hListView, &lvi);
                ListView_SetItemText(hListView, itemIndex, 1, (LPWSTR)g_allWindows[i].processName.c_str());
                itemIndex++;
            }
        }
        break;

        case IDOK:
        {
            int sel = ListView_GetNextItem(hListView, -1, LVNI_SELECTED);
            if (sel >= 0) {
                LVITEM lvi = { 0 };
                lvi.mask = LVIF_PARAM;
                lvi.iItem = sel;
                ListView_GetItem(hListView, &lvi);
                size_t idx = (size_t)lvi.lParam;
                if (idx < g_allWindows.size()) {
                    AddWindowToList(g_allWindows[idx].hwnd);
                }
            }
            EndDialog(hDlg, IDOK);
        }
        break;

        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            break;
        }
        return (INT_PTR)TRUE;

    case WM_NOTIFY:
        if (theme::NotifyDraw(hDlg, lParam)) return (INT_PTR)TRUE;
        if (((LPNMHDR)lParam)->code == NM_DBLCLK && ((LPNMHDR)lParam)->idFrom == IDC_LIST_ALLWINDOWS) {
            SendMessage(hDlg, WM_COMMAND, IDOK, 0);
        }
        return (INT_PTR)TRUE;
    }
    return (INT_PTR)FALSE;
}

INT_PTR CALLBACK AboutProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    {
        INT_PTR r = 0;
        if (theme::CtlColor(hDlg, message, wParam, lParam, r)) return r;
    }
    switch (message)
    {
    case WM_PAINT:
    {
        static const RECT cards[] = { { 12, 12, 308, 130 } };
        theme::PaintCards(hDlg, cards, ARRAYSIZE(cards));
        return (INT_PTR)TRUE;
    }
    case WM_DRAWITEM:
        theme::DrawButton((DRAWITEMSTRUCT*)lParam);
        return (INT_PTR)TRUE;
    case WM_INITDIALOG:
        theme::Apply(hDlg);
        return (INT_PTR)TRUE;

    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
            EndDialog(hDlg, LOWORD(wParam));
            return (INT_PTR)TRUE;
        }
        break;
    }
    return (INT_PTR)FALSE;
}

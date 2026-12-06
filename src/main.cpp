#include "timer.h"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <wtsapi32.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>

namespace {
constexpr wchar_t className[] = L"SmokeLimiter.Widget.1";
constexpr UINT themeChanged = WM_APP + 1;
constexpr UINT_PTR clockId = 1;
enum class Theme : unsigned { system, light, dark };
enum Id { TimeText = 100, CountText, RemainingLabel, AvailableLabel, Heading, Minutes,
          Unit, Apply, Cancel, Up, Down, Use = 200, Interval, Sound, Appearance,
          SystemTheme, LightTheme, DarkTheme, Quit };
constexpr wchar_t menuLabels[][24] = {L"Use one", L"Set interval…", L"Sound on", L"Appearance",
                                     L"Follow Windows", L"Light", L"Dark", L"Exit"};

Millis clockNow() {
    ULONGLONG ticks;
    QueryInterruptTime(&ticks);
    return ticks / 10000;
}

struct Colors { COLORREF bg, text, label, accent, onAccent, line, hover; };

COLORREF blend(COLORREF from, COLORREF to, double amount) {
    auto channel = [amount](int a, int b) { return std::lround(a + (b-a)*amount); };
    return RGB(channel(GetRValue(from), GetRValue(to)), channel(GetGValue(from), GetGValue(to)),
               channel(GetBValue(from), GetBValue(to)));
}

// The interior is a single GDI fill. Only the four small corner patches need blending.
void fillRoundedButton(HDC dc, const RECT& box, int radius, COLORREF fill, COLORREF surface) {
    HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, fill);
    FillRect(dc, &box, brush);
    radius = std::min<int>(radius, std::min(box.right-box.left, box.bottom-box.top)/2);
    for (int y = 0; y < radius; ++y) {
        for (int x = 0; x < radius; ++x) {
            const double dx = radius - x - 0.5, dy = radius - y - 0.5;
            const double coverage = radius + 0.5 - std::sqrt(dx*dx + dy*dy);
            if (coverage >= 1) continue;
            const COLORREF edge = blend(surface, fill, std::max(0.0, coverage));
            SetPixelV(dc, box.left+x, box.top+y, edge);
            SetPixelV(dc, box.right-1-x, box.top+y, edge);
            SetPixelV(dc, box.left+x, box.bottom-1-y, edge);
            SetPixelV(dc, box.right-1-x, box.bottom-1-y, edge);
        }
    }
}

class Widget {
public:
    HWND window{};
    Theme theme = Theme::system;
    bool sound = true;
    Timer timer;
    bool editing = true;
    bool ready{}, locked{}, displayOff{}, armed{}, highContrast{};
    int dpi = 96;
    HBRUSH background{};
    HFONT normal{}, large{}, labelFont{}, countFont{};
    HPOWERNOTIFY displayNotify{};
    winrt::Windows::UI::ViewManagement::UISettings systemTheme{nullptr};
    winrt::event_token colorToken{};
    Colors colors{};
    int progress = -1;
    int px(int n) const { return MulDiv(n, dpi, 96); }
    HWND item(int id) const { return GetDlgItem(window, id); }
    bool active() const { return !locked && !displayOff; }

    void setText(int id, const std::wstring& text) {
        wchar_t old[96]{};
        GetWindowTextW(item(id), old, ARRAYSIZE(old));
        if (text != old) SetWindowTextW(item(id), text.c_str());
    }

    void createControl(int id, LPCWSTR type, LPCWSTR label, DWORD style) {
        CreateWindowExW(0, type, label, WS_CHILD | style, 0, 0, 1, 1, window,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    }

    void initialize() {
        dpi = GetDpiForWindow(window);
        // Older compositors retain square corners; a binary window region would alias.
        const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
        DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
        createControl(TimeText, L"STATIC", L"", SS_CENTER | SS_CENTERIMAGE);
        createControl(CountText, L"STATIC", L"", SS_RIGHT | SS_CENTERIMAGE);
        createControl(RemainingLabel, L"STATIC", L"Remaining", SS_CENTER);
        createControl(AvailableLabel, L"STATIC", L"Available", SS_LEFT | SS_CENTERIMAGE);
        createControl(Use, L"BUTTON", L"Use one", BS_OWNERDRAW | WS_TABSTOP);
        createControl(Heading, L"STATIC", L"Set interval", SS_LEFT);
        createControl(Minutes, L"EDIT", L"", ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL | WS_TABSTOP | WS_BORDER);
        SendMessageW(item(Minutes), EM_SETLIMITTEXT, 4, 0);
        createControl(Unit, L"STATIC", L"minutes", SS_LEFT | SS_CENTERIMAGE);
        createControl(Apply, L"BUTTON", L"Start timer", BS_OWNERDRAW | WS_TABSTOP);
        createControl(Cancel, L"BUTTON", L"Cancel", BS_OWNERDRAW | WS_TABSTOP);
        createControl(Up, L"BUTTON", L"+", BS_OWNERDRAW);
        createControl(Down, L"BUTTON", L"−", BS_OWNERDRAW);
        SetDlgItemInt(window, Minutes, timer.minutes, FALSE);
        try {
            systemTheme = winrt::Windows::UI::ViewManagement::UISettings();
            colorToken = systemTheme.ColorValuesChanged([hwnd = window](auto const&, auto const&) {
                PostMessageW(hwnd, themeChanged, 0, 0);
            });
        } catch (const winrt::hresult_error&) { /* Manual palettes are always available. */ }
        displayNotify = RegisterPowerSettingNotification(window, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
        WTSRegisterSessionNotification(window, NOTIFY_FOR_THIS_SESSION);
        ready = true;
        makeFonts();
        updateTheme();
        layout();
        tick();
        armClock();
    }

    void clearFonts() {
        for (auto f : {normal, large, labelFont, countFont}) if (f) DeleteObject(f);
    }
    void makeFonts() {
        auto font = [&](int size, int weight) {
            return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        };
        auto oldNormal = normal, oldLarge = large, oldSmall = labelFont, oldCount = countFont;
        normal = font(15, FW_NORMAL); labelFont = font(13, FW_NORMAL); large = font(30, FW_SEMIBOLD);
        countFont = font(20, FW_SEMIBOLD);
        for (int id = TimeText; id <= Down; ++id) {
            HFONT f = id == TimeText ? large : id == CountText ? countFont :
                      id == RemainingLabel || id == AvailableLabel ? labelFont : normal;
            SendMessageW(item(id), WM_SETFONT, reinterpret_cast<WPARAM>(f), FALSE);
        }
        SendMessageW(item(Use), WM_SETFONT, reinterpret_cast<WPARAM>(normal), FALSE);
        for (auto f : {oldNormal, oldLarge, oldSmall, oldCount}) if (f) DeleteObject(f);
    }
    void updateTheme() {
        HIGHCONTRASTW hc{sizeof(hc)};
        highContrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
                       (hc.dwFlags & HCF_HIGHCONTRASTON);
        bool dark = theme == Theme::dark;
        if (theme == Theme::system && systemTheme) {
            try {
                auto c = systemTheme.GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::Foreground);
                dark = 5*c.G + 2*c.R + c.B > 8*128;
            } catch (const winrt::hresult_error&) {}
        }
        if (highContrast) {
            colors = {GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_WINDOWTEXT),
                      GetSysColor(COLOR_HIGHLIGHT), GetSysColor(COLOR_HIGHLIGHTTEXT),
                      GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_HIGHLIGHT)};
        } else if (dark) {
            colors = {RGB(35,38,37), RGB(241,243,239), RGB(187,195,188), RGB(153,217,164),
                      RGB(23,36,27), RGB(86,93,88), RGB(59,66,61)};
        } else {
            colors = {RGB(248,245,239), RGB(37,39,36), RGB(80,86,80), RGB(49,102,66),
                      RGB(255,255,255), RGB(194,192,184), RGB(225,233,224)};
        }
        const COLORREF border = highContrast ? DWMWA_COLOR_DEFAULT : DWMWA_COLOR_NONE;
        DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &border, sizeof(border));
        if (background) DeleteObject(background);
        background = CreateSolidBrush(colors.bg);
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }

    void layout() {
        const int split = timer.minutes >= 60 ? 160 : 128;
        const int countWidth = 13 * static_cast<int>(std::to_wstring(timer.available).size());
        const int labelWidth = 51, gap = 4;
        const int headerWidth = countWidth + gap + labelWidth;
        const int rightWidth = std::max(92, headerWidth + 16);
        const int width = editing ? 220 : split + rightWidth;
        const int height = editing ? 134 : 80;
        RECT r{}; GetWindowRect(window, &r);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi);
        const int x = std::clamp<int>(r.left, mi.rcWork.left, std::max<LONG>(mi.rcWork.left, mi.rcWork.right-px(width)));
        const int y = std::clamp<int>(r.top, mi.rcWork.top, std::max<LONG>(mi.rcWork.top, mi.rcWork.bottom-px(height)));
        SetWindowPos(window, HWND_TOPMOST, x, y, px(width), px(height), SWP_NOACTIVATE);
        auto place = [&](int id, int left, int top, int w, int h, bool visible) {
            SetWindowPos(item(id), nullptr, px(left), px(top), px(w), px(h),
                         SWP_NOZORDER | SWP_NOACTIVATE | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
        };
        const int headerLeft = split + (rightWidth - headerWidth) / 2;
        const int buttonWidth = std::min(96, rightWidth - 16);
        place(TimeText, 3, 7, split-6, 38, !editing);
        place(CountText, headerLeft, 6, countWidth, 28, !editing);
        place(RemainingLabel, 3, 45, split-6, 22, !editing);
        place(AvailableLabel, headerLeft + countWidth + gap, 6, labelWidth, 28, !editing);
        place(Use, split + (rightWidth - buttonWidth) / 2, 39, buttonWidth, 28, !editing);
        place(Heading, 14, 10, 194, 21, editing);
        place(Minutes, 14, 40, 52, 30, editing);
        place(Down, 68, 40, 25, 30, editing);
        place(Up, 94, 40, 25, 30, editing);
        place(Unit, 125, 40, 84, 30, editing);
        place(Apply, 14, 86, 103, 32, editing);
        place(Cancel, 125, 86, 80, 32, editing && timer.running());
        setText(Apply, timer.running() ? L"Apply" : L"Start timer");
        InvalidateRect(window, nullptr, FALSE);
    }

    void armClock() {
        const bool needed = timer.running() && active();
        if (needed && !armed)
            armed = SetCoalescableTimer(window, clockId, 1000, nullptr, 80) != 0;
        if (!needed && armed) { KillTimer(window, clockId); armed = false; }
    }
    void refresh(Millis now) {
        if (!timer.running() || editing) return;
        const auto seconds = (timer.remaining(now) + 999) / 1000;
        wchar_t value[32];
        if (timer.minutes >= 60)
            swprintf_s(value, L"%llu:%02llu:%02llu", seconds/3600, seconds/60%60, seconds%60);
        else
            swprintf_s(value, L"%02llu:%02llu", seconds/60, seconds%60);
        setText(TimeText, value);
        setText(CountText, std::to_wstring(timer.available));
        const bool canUse = timer.available != 0;
        if (canUse != static_cast<bool>(IsWindowEnabled(item(Use)))) {
            if (!canUse && GetFocus() == item(Use)) SetFocus(window);
            EnableWindow(item(Use), canUse);
        }
        RECT r{}; GetClientRect(window, &r);
        const int filled = static_cast<int>((timer.duration()-timer.remaining(now))*r.right/timer.duration());
        if (filled != progress) {
            progress = filled;
            r.top = r.bottom - px(4);
            InvalidateRect(window, &r, FALSE);
        }
    }
    void settle(Millis now) {
        const auto before = timer.available;
        if (!timer.settle(now)) return;
        if (std::to_wstring(before).size() != std::to_wstring(timer.available).size()) layout();
        if (sound && active())
            PlaySoundW(MAKEINTRESOURCEW(101), GetModuleHandleW(nullptr), SND_RESOURCE | SND_ASYNC | SND_NODEFAULT);
    }
    void tick() {
        const auto now = clockNow();
        settle(now);
        refresh(now);
    }
    void activityChanged() {
        if (active()) tick();
        armClock();
    }

    void command(int id) {
        const auto now = clockNow();
        settle(now);
        switch (id) {
        case Use: {
            const auto before = timer.available;
            timer.useOne(now);
            if (std::to_wstring(before).size() != std::to_wstring(timer.available).size()) layout();
            break;
        }
        case Interval:
            editing = true;
            SetDlgItemInt(window, Minutes, timer.minutes, FALSE);
            layout();
            SetFocus(item(Minutes));
            SendMessageW(item(Minutes), EM_SETSEL, 0, -1);
            return;
        case Up: case Down: {
            int value = static_cast<int>(GetDlgItemInt(window, Minutes, nullptr, FALSE));
            SetDlgItemInt(window, Minutes, std::clamp(value + (id == Up ? 1 : -1), 1, 1440), FALSE);
            return;
        }
        case Apply: {
            BOOL valid{};
            auto n = GetDlgItemInt(window, Minutes, &valid, FALSE);
            if (!valid || n < 1 || n > 1440) {
                MessageBoxW(window, L"Enter a whole number from 1 to 1440 minutes.", L"Set interval", MB_OK);
                SetFocus(item(Minutes)); return;
            }
            timer.start(n, now);
            editing = false;
            SetFocus(window);
            layout();
            armClock();
            break;
        }
        case Cancel:
            if (timer.running()) { editing = false; layout(); SetFocus(window); refresh(now); }
            return;
        case Sound: sound = !sound; break;
        case SystemTheme: case LightTheme: case DarkTheme:
            theme = static_cast<Theme>(id-SystemTheme);
            updateTheme(); break;
        case Quit: DestroyWindow(window); return;
        default: return;
        }
        refresh(now);
    }

    void paint() {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        RECT r{}; GetClientRect(window, &r);
        FillRect(dc, &ps.rcPaint, background);
        HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, colors.line);
        if (highContrast) FrameRect(dc, &r, brush);
        if (!editing) {
            const int split = px(timer.minutes >= 60 ? 160 : 128);
            RECT divider{split, px(12), split+1, r.bottom-px(14)};
            FillRect(dc, &divider, brush);
            RECT line{0, r.bottom-px(3), r.right, r.bottom};
            FillRect(dc, &line, brush);
            line.right = std::max(0, progress);
            SetDCBrushColor(dc, colors.accent);
            FillRect(dc, &line, brush);
        }
        EndPaint(window, &ps);
    }
    LRESULT controlColors(HDC dc, HWND child) const {
        const int id = GetDlgCtrlID(child);
        const auto color = id == CountText && !highContrast ? colors.accent :
            (id == RemainingLabel || id == AvailableLabel ? colors.label : colors.text);
        SetTextColor(dc, color); SetBkColor(dc, colors.bg);
        return reinterpret_cast<LRESULT>(background);
    }
    void drawItem(const DRAWITEMSTRUCT& d) const {
        const bool menu = d.CtlType == ODT_MENU;
        int id = menu ? static_cast<int>(d.itemData) : static_cast<int>(d.CtlID);
        RECT box = d.rcItem;
        bool selected = d.itemState & ODS_SELECTED;
        const bool primary = !menu && id == Apply;
        COLORREF bg = primary ? colors.accent : (selected || (!menu && id != Cancel)) ? colors.hover : colors.bg;
        COLORREF fg = primary || (highContrast && bg == colors.hover) ? colors.onAccent : colors.text;
        if (d.itemState & ODS_DISABLED) fg = highContrast ? GetSysColor(COLOR_GRAYTEXT) : colors.label;
        HDC dc = d.hDC;
        int saved = SaveDC(dc);
        HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, bg);
        if (!menu && id == Use && !highContrast) {
            const bool disabled = (d.itemState & ODS_DISABLED) != 0;
            const double tint = disabled ? 0.06 : selected ? 0.42 : 0.24;
            fillRoundedButton(dc, box, px(5), blend(colors.bg, colors.accent, tint), colors.bg);
        } else {
            FillRect(dc, &box, brush);
        }
        SetTextColor(dc, fg); SetBkMode(dc, TRANSPARENT); SelectObject(dc, normal);
        if (menu && id >= Use && id <= Quit) {
            RECT textBox = box; textBox.left += px(28);
            DrawTextW(dc, menuLabels[id-Use], -1, &textBox, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
            if (d.itemState & ODS_CHECKED) {
                RECT mark = box; mark.right = mark.left + px(26);
                DrawTextW(dc, L"✓", 1, &mark, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            }
        } else {
            wchar_t label[48]{}; GetWindowTextW(d.hwndItem, label, ARRAYSIZE(label));
            DrawTextW(dc, label, -1, &box, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            if (d.itemState & ODS_FOCUS) {
                InflateRect(&box, -px(3), -px(3));
                DrawFocusRect(dc, &box);
            }
        }
        RestoreDC(dc, saved);
    }
    void menu(POINT p) {
        tick();
        HMENU root = CreatePopupMenu(), appearance = CreatePopupMenu();
        if (!root || !appearance) { if (root) DestroyMenu(root); if (appearance) DestroyMenu(appearance); return; }
        auto append = [&](HMENU dest, int id, UINT state = 0, HMENU sub = nullptr) {
            MENUITEMINFOW m{sizeof(m)};
            m.fMask = MIIM_ID | MIIM_FTYPE | MIIM_STRING | MIIM_STATE | MIIM_DATA;
            m.fType = highContrast ? MFT_STRING : MFT_OWNERDRAW;
            m.dwTypeData = const_cast<wchar_t*>(menuLabels[id-Use]);
            m.wID = id; m.fState = state; m.dwItemData = id;
            if (sub) { m.fMask |= MIIM_SUBMENU; m.hSubMenu = sub; }
            InsertMenuItemW(dest, GetMenuItemCount(dest), TRUE, &m);
        };
        for (int id = SystemTheme; id <= DarkTheme; ++id)
            append(appearance, id, static_cast<unsigned>(id-SystemTheme) == static_cast<unsigned>(theme) ? MFS_CHECKED : 0);
        append(root, Use, timer.available ? 0 : MFS_DISABLED);
        append(root, Interval); append(root, Sound, sound ? MFS_CHECKED : 0);
        append(root, Appearance, 0, appearance); AppendMenuW(root, MF_SEPARATOR, 0, nullptr); append(root, Quit);
        // Own the brush for the entire nested menu loop, including live system-theme changes.
        HBRUSH menuBg = CreateSolidBrush(colors.bg);
        MENUINFO info{sizeof(info)};
        info.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS; info.hbrBack = menuBg;
        if (!highContrast) SetMenuInfo(root, &info);
        if (p.x == -1 && p.y == -1) { RECT r; GetWindowRect(window, &r); p = {r.left+px(10),r.bottom}; }
        SetForegroundWindow(window);
        int id = TrackPopupMenuEx(root, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, window, nullptr);
        DestroyMenu(root); DeleteObject(menuBg);
        if (id) command(id);
    }
    void cleanup() {
        if (systemTheme && colorToken.value) systemTheme.ColorValuesChanged(colorToken);
        if (displayNotify) UnregisterPowerSettingNotification(displayNotify);
        WTSUnRegisterSessionNotification(window);
        clearFonts();
        if (background) DeleteObject(background);
    }
};

LRESULT CALLBACK wndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto* a = reinterpret_cast<Widget*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        a = static_cast<Widget*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        a->window = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(a));
    }
    if (!a || !a->ready) return DefWindowProcW(w,msg,wp,lp);
    switch (msg) {
    case WM_TIMER: if (wp == clockId && a->active()) a->tick(); return 0;
    case WM_PAINT: a->paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT:
        return a->controlColors(reinterpret_cast<HDC>(wp), reinterpret_cast<HWND>(lp));
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED) a->command(LOWORD(wp));
        return 0;
    case WM_MEASUREITEM: {
        auto* m = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
        if (m->CtlType == ODT_MENU) { m->itemHeight = a->px(28); m->itemWidth = a->px(144); return TRUE; }
        break;
    }
    case WM_DRAWITEM: a->drawItem(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
    case WM_CONTEXTMENU: a->menu({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}); return 0;
    case WM_RBUTTONUP: { POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}; ClientToScreen(w, &p); a->menu(p); return 0; }
    case WM_LBUTTONDOWN: SendMessageW(w, WM_NCLBUTTONDOWN, HTCAPTION, lp); return 0;
    case WM_EXITSIZEMOVE: a->tick(); return 0;
    case WM_DPICHANGED: {
        a->dpi = HIWORD(wp);
        auto* r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(w, nullptr, r->left,r->top,0,0,SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
        a->makeFonts(); a->layout(); a->tick(); return 0;
    }
    case WM_DISPLAYCHANGE: a->layout(); a->tick(); return 0;
    case WM_SYSCOLORCHANGE: case WM_SETTINGCHANGE: case WM_THEMECHANGED: case themeChanged:
        a->updateTheme(); return 0;
    case WM_WTSSESSION_CHANGE:
        if (wp == WTS_SESSION_LOCK || wp == WTS_SESSION_UNLOCK) {
            a->locked = wp == WTS_SESSION_LOCK; a->activityChanged();
        }
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_POWERSETTINGCHANGE) {
            auto* p = reinterpret_cast<POWERBROADCAST_SETTING*>(lp);
            if (IsEqualGUID(p->PowerSetting, GUID_CONSOLE_DISPLAY_STATE) && p->DataLength == sizeof(DWORD)) {
                a->displayOff = p->Data[0] == 0; a->activityChanged();
            }
        } else if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) a->activityChanged();
        return TRUE;
    case WM_CLOSE: return 0; // Explicit Exit command owns ordinary shutdown.
    case WM_QUERYENDSESSION: return TRUE;
    case WM_DESTROY: a->cleanup(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    HANDLE single = CreateMutexW(nullptr, FALSE, L"Local\\SmokeLimiter.Widget.1");
    if (!single) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(className, nullptr);
        if (existing) SetForegroundWindow(existing);
        CloseHandle(single); return 0;
    }
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    INITCOMMONCONTROLSEX ic{sizeof(ic), ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic);
    WNDCLASSW wc{};
    wc.hInstance = instance; wc.lpszClassName = className; wc.lpfnWndProc = wndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc)) return 1;
    Widget app;
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const int scale = GetDpiForSystem();
    POINT p{work.right-MulDiv(244,scale,96), work.top+MulDiv(24,scale,96)};
    HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_APPWINDOW, className, L"Smoke Limiter",
        WS_POPUP | WS_CLIPCHILDREN, p.x,p.y,220,80,nullptr,nullptr,instance,&app);
    if (!w) return 1;
    app.initialize();
    ShowWindow(w, SW_SHOWNORMAL);
    if (app.editing) SetFocus(app.item(Minutes));
    MSG msg{};
    BOOL result;
    while ((result = GetMessageW(&msg,nullptr,0,0)) > 0) {
        if (msg.message == WM_KEYDOWN && (msg.wParam == VK_APPS ||
            (msg.wParam == VK_F10 && GetKeyState(VK_SHIFT) < 0))) { app.menu({-1,-1}); continue; }
        if (app.editing && msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            app.command(GetFocus() == app.item(Cancel) ? Cancel : Apply); continue;
        }
        if (app.editing && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) { app.command(Cancel); continue; }
        if (!app.editing && msg.message == WM_KEYDOWN && IsWindowEnabled(app.item(Use))) {
            if (msg.wParam == VK_TAB) { SetFocus(app.item(Use)); continue; }
            if (msg.wParam == VK_RETURN && GetFocus() == app.item(Use)) { app.command(Use); continue; }
        }
        if (app.editing && IsDialogMessageW(w, &msg)) continue;
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    CloseHandle(single);
    return result < 0 ? 1 : 0;
}

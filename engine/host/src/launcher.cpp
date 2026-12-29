/*
 * The launcher (launcher.h). Its parts are Windows' own controls, so the keyboard and a screen reader work as in any
 * window; only their colours are the settings panel's.
 */

#include "ps2host/launcher.h"

#include <cstdio>
#include <filesystem>
#include <vector>

#include "ps2host/disc.h"
#include "ps2host/run.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>

// Version 6 of the controls: the one that lets a window paint its buttons (NM_CUSTOMDRAW).
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' \
version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace ps2host {

namespace {

std::string Sha256(std::vector<u8>& data) {
    UCHAR digest[32] = {};
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, data.data(), ULONG(data.size()), digest, sizeof digest);
    std::string text;
    for (UCHAR byte : digest) {
        char hex[3];
        std::snprintf(hex, sizeof hex, "%02x", byte);
        text += hex;
    }
    return text;
}

/* A disc's code as its box has it: "SLES-53544" for "SLES_535.44". */
std::string Code(std::string executable) {
    if (executable.size() == 11 && executable[4] == '_' && executable[8] == '.')
        executable.erase(8, 1).replace(4, 1, "-");
    return executable;
}

// The settings panel's colours (window.cpp), and a few of the launcher's.
constexpr COLORREF kBack = RGB(16, 20, 32), kText = RGB(235, 235, 235), kBlue = RGB(120, 190, 255),
                   kYellow = RGB(255, 210, 60), kDim = RGB(150, 160, 180), kRed = RGB(255, 130, 120),
                   kGreen = RGB(120, 220, 140);

constexpr int kWidth = 620, kMargin = 32;
constexpr UINT kValuesPerOption = 16;               // an option's buttons are kOptions + its index * this + the value
enum Id : UINT { kPlay = 100, kChoose, kTitle, kSubtitle, kHeading, kNote, kPath, kStatus, kOptions = 200 };

struct State {
    GameDisc game;
    std::string disc, problem;
    bool play = false;
    HWND window = nullptr;
    HBRUSH back = nullptr;
} g;

HWND Part(UINT id) { return GetDlgItem(g.window, int(id)); }

/* The player's image of `name`, from Windows' own dialog; "" if they leave it.
   shortcut: a path with letters outside Windows' code page can't be opened, as in the rest of the host, until the
   program's manifest asks for UTF-8 (activeCodePage). */
std::string PickDisc(const std::string& name) {
    char file[MAX_PATH] = {};
    const std::string title = "Choose your image of " + name;
    OPENFILENAMEA dialog = {};
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = g.window;
    dialog.lpstrFilter = "Disc images (*.iso; *.cue; *.bin)\0*.iso;*.cue;*.bin\0All files (*.*)\0*.*\0";
    dialog.lpstrFile = file;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrTitle = title.c_str();
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameA(&dialog) ? file : "";
}

/* Looks at the image known now: Play works only when it is the right one. */
void CheckDisc() {
    g.problem = DiscProblem(g.disc, g.game);
    SetWindowTextA(Part(kPath), g.disc.empty() ? "No image chosen yet." : g.disc.c_str());
    SetWindowTextA(Part(kStatus), g.disc.empty()      ? ""
                                  : g.problem.empty() ? "This is the right disc."
                                                      : g.problem.c_str());
    EnableWindow(Part(kPlay), g.problem.empty());
    SetFocus(Part(g.problem.empty() ? kPlay : kChoose));
}

LRESULT PaintButton(const NMCUSTOMDRAW& draw) {
    if (draw.dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;
    const HWND button = draw.hdr.hwndFrom;
    const bool off = draw.uItemState & CDIS_DISABLED, hot = draw.uItemState & (CDIS_HOT | CDIS_SELECTED);
    const bool chosen = SendMessageA(button, BM_GETCHECK, 0, 0) == BST_CHECKED;
    char text[64] = {};
    GetWindowTextA(button, text, sizeof text);
    RECT r = draw.rc;
    const HBRUSH brush = HBRUSH(GetStockObject(DC_BRUSH));
    COLORREF fill = hot && !off ? RGB(58, 72, 110) : RGB(36, 44, 68);
    if (draw.hdr.idFrom == kPlay && !off) fill = hot ? RGB(56, 176, 88) : RGB(40, 146, 70);
    SetDCBrushColor(draw.hdc, chosen ? kYellow : fill);
    FillRect(draw.hdc, &r, brush);
    SelectObject(draw.hdc, HGDIOBJ(SendMessageA(button, WM_GETFONT, 0, 0)));
    SetBkMode(draw.hdc, TRANSPARENT);
    SetTextColor(draw.hdc, chosen ? kBack : off ? kDim : kText);
    DrawTextA(draw.hdc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (draw.uItemState & CDIS_FOCUS) {             // where the keyboard is
        InflateRect(&r, -3, -3);
        SetDCBrushColor(draw.hdc, chosen ? kBack : kText);
        FrameRect(draw.hdc, &r, brush);
    }
    return CDRF_SKIPDEFAULT;
}

LRESULT CALLBACK LauncherProc(HWND window, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
        case WM_CTLCOLORSTATIC: {
            const UINT id = UINT(GetDlgCtrlID(HWND(l)));
            COLORREF colour = kText;
            if (id == kHeading) colour = kBlue;
            if (id == kSubtitle || id == kNote) colour = kDim;
            if (id == kStatus) colour = g.problem.empty() ? kGreen : kRed;
            SetTextColor(HDC(w), colour);
            SetBkColor(HDC(w), kBack);
            return LRESULT(g.back);
        }
        case WM_NOTIFY:
            if (reinterpret_cast<const NMHDR*>(l)->code == UINT(NM_CUSTOMDRAW))
                return PaintButton(*reinterpret_cast<const NMCUSTOMDRAW*>(l));
            break;
        case WM_COMMAND: {
            UINT id = LOWORD(w);
            if (id == IDOK) id = UINT(GetDlgCtrlID(GetFocus()));           // Enter: the button the keyboard is on
            if (id == kChoose) {
                const std::string disc = PickDisc(g.game.name);
                if (!disc.empty()) g.disc = disc;
                CheckDisc();
            } else if (id >= kOptions) {
                const UINT first = id - (id - kOptions) % kValuesPerOption;
                const PortOption& option = PortOptions()[(id - kOptions) / kValuesPerOption];
                option.set(int(id - first));
                for (int i = 0; i < int(option.values.size()); ++i)         // (the port may not have taken it)
                    SendMessageA(Part(first + UINT(i)), BM_SETCHECK, i == option.now() ? BST_CHECKED : BST_UNCHECKED, 0);
            } else if (id == IDCANCEL || (id == kPlay && g.problem.empty())) {
                g.play = id == kPlay;
                DestroyWindow(window);
            }
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcA(window, message, w, l);
}

}  // namespace

std::string DiscProblem(Disc& disc, const GameDisc& game) {
    std::string boot = disc.BootPath();                                   // "\\SLES_535.44;1"
    boot = boot.substr(0, boot.find(';'));
    boot.erase(0, boot.find_first_not_of("\\/"));
    if (boot.empty()) return "This is not an image of a PlayStation 2 disc.";
    if (_stricmp(boot.c_str(), game.executable.c_str()) != 0)
        return "This is another disc, " + Code(boot) + ". The one needed is " + Code(game.executable) + ".";
    std::vector<u8> executable;
    if (!game.sha256.empty() && (!disc.ReadFile(boot, &executable) || Sha256(executable) != game.sha256))
        return "The program on this disc is not the original one, or it is damaged.";
    return "";
}

std::string DiscProblem(const std::string& path, const GameDisc& game) {
    Disc disc;
    return disc.Open(path) ? DiscProblem(disc, game) : "This file is gone, or it can't be opened.";
}

bool TakeFromDisc(const GameDisc& from, const std::vector<std::string>& files, const std::string& folder) {
    std::string image, problem;
    do {
        image = PickDisc(from.name);
        if (image.empty()) return false;
        problem = DiscProblem(image, from);
        if (!problem.empty()) MessageBoxA(g.window, problem.c_str(), from.title.c_str(), MB_OK | MB_ICONWARNING);
    } while (!problem.empty());
    const HCURSOR arrow = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    Disc disc;
    bool copied = disc.Open(image);
    for (const std::string& file : files)
        copied = copied && disc.SaveFile(file, (std::filesystem::path(folder) / file).string());
    SetCursor(arrow);
    if (!copied)
        MessageBoxA(g.window, ("Its files could not be copied to " + folder + ". Is the disk full?").c_str(),
                    from.title.c_str(), MB_OK | MB_ICONWARNING);
    return copied;
}

std::string Launcher(std::string disc, const GameDisc& game) {
    // Sharp on the main screen whatever its scale; the thread's own way is put back for the game's window.
    const DPI_AWARENESS_CONTEXT before = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    const int dpi = int(GetDpiForSystem());
    const auto scaled = [dpi](int size) { return MulDiv(size, dpi, 96); };
    InitCommonControls();
    g = {};
    g.game = game;
    g.disc = std::move(disc);
    g.back = CreateSolidBrush(kBack);

    const HINSTANCE instance = GetModuleHandleA(nullptr);
    WNDCLASSA wc = {};
    wc.lpfnWndProc = LauncherProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconA(instance, MAKEINTRESOURCEA(1));                    // the port's, when it has one
    wc.hbrBackground = g.back;
    wc.lpszClassName = "ps2host launcher";
    RegisterClassA(&wc);
    constexpr DWORD kStyle = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    g.window = CreateWindowA(wc.lpszClassName, game.title.c_str(), kStyle, 0, 0, 0, 0, nullptr, nullptr, instance,
                             nullptr);
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(g.window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);

    std::vector<HFONT> fonts;
    const auto font = [&](int size, int weight) {
        fonts.push_back(CreateFontA(-scaled(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                                    "Segoe UI"));
        return fonts.back();
    };
    const HFONT title = font(30, FW_SEMIBOLD), strong = font(14, FW_BOLD), plain = font(15, FW_NORMAL);
    const auto add = [&](const char* kind, const std::string& text, DWORD style, UINT id, HFONT with, int x, int y,
                         int w, int h) {
        const HWND part = CreateWindowA(kind, text.c_str(), WS_CHILD | WS_VISIBLE | style, scaled(x), scaled(y),
                                        scaled(w), scaled(h), g.window, HMENU(UINT_PTR(id)), instance, nullptr);
        SendMessageA(part, WM_SETFONT, WPARAM(with), FALSE);
        return part;
    };
    constexpr int kInner = kWidth - 2 * kMargin;
    add("STATIC", game.title, SS_NOPREFIX, kTitle, title, kMargin, 24, kInner, 42);
    add("STATIC", "Unofficial PC port", 0, kSubtitle, plain, kMargin, 66, kInner, 22);
    add("STATIC", "YOUR DISC", 0, kHeading, strong, kMargin, 108, kInner, 20);
    add("STATIC",
        "The game is read from your own PlayStation 2 disc: choose an image (.iso) of it. "
        "It must be " + game.name + ".",
        SS_NOPREFIX, kNote, plain, kMargin, 130, kInner, 42);
    add("BUTTON", "Choose image...", WS_TABSTOP, kChoose, plain, kMargin, 184, 150, 36);
    add("STATIC", "", SS_NOPREFIX | SS_PATHELLIPSIS, kPath, plain, kMargin + 166, 182, kInner - 166, 20);
    add("STATIC", "", SS_NOPREFIX, kStatus, plain, kMargin + 166, 202, kInner - 166, 40);
    int y = 252;
    const auto& options = PortOptions();
    for (UINT i = 0; i < options.size(); ++i) {
        const PortOption& option = options[i];
        if (!option.launcher) continue;
        std::string name = option.name;
        CharUpperA(name.data());
        add("STATIC", name, 0, kHeading, strong, kMargin, y, kInner, 20);
        const int count = int(option.values.size()), width = (kInner - (count - 1) * 8) / count;
        for (int value = 0; value < count; ++value) {
            const HWND button = add("BUTTON", option.values[std::size_t(value)],
                                    BS_AUTORADIOBUTTON | BS_PUSHLIKE | (value ? 0 : WS_GROUP),
                                    kOptions + i * kValuesPerOption + UINT(value), plain,
                                    kMargin + value * (width + 8), y + 26, width, 36);
            if (value == option.now()) SendMessageA(button, BM_SETCHECK, BST_CHECKED, 0);      // Tab stops here
        }
        y += 86;
    }
    add("BUTTON", "Play", WS_GROUP | WS_TABSTOP, kPlay, font(18, FW_SEMIBOLD), kMargin, y, kInner, 48);

    // The window around them, in the middle of the main screen.
    RECT size = {0, 0, scaled(kWidth), scaled(y + 48 + kMargin)}, screen = {};
    AdjustWindowRect(&size, kStyle, FALSE);
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &screen, 0);
    const int w = size.right - size.left, h = size.bottom - size.top;
    SetWindowPos(g.window, nullptr, (screen.left + screen.right - w) / 2, (screen.top + screen.bottom - h) / 2, w, h,
                 SWP_NOZORDER | SWP_SHOWWINDOW);
    SetForegroundWindow(g.window);
    CheckDisc();

    MSG message;
    while (g.window && GetMessageA(&message, nullptr, 0, 0) > 0)
        if (!IsDialogMessageA(g.window, &message)) {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
    for (HFONT made : fonts) DeleteObject(made);
    UnregisterClassA(wc.lpszClassName, instance);                           // (its background brush goes with it)
    SetThreadDpiAwarenessContext(before);
    return g.play ? g.disc : "";
}

}  // namespace ps2host

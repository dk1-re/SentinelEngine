#include "lab.hpp"

#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cwchar>
#include <string_view>

namespace lab {
using Clock = std::chrono::steady_clock;

int Lab::tab_under_cursor() const {
    for (int i = 0; i < static_cast<int>(patrol::unit_count); ++i) {
        if (hover(tab(i))) return i;
    }
    return -1;
}

bool Lab::over_control() const {
    return hover(play) || hover(step) || hover(reset) || hover(speed) ||
           hover(paths) || hover(ping) || tab_under_cursor() >= 0;
}

void Lab::sync_selection() {
    if (!follow_signal) return;
    if (const auto* marker = sim->entities().try_get<patrol::Beacon>(sim->beacon())) {
        selected = marker->responder;
    }
    follow_signal = false;
}

bool Lab::key(unsigned code) {
    if (code >= '1' && code <= '4') {
        selected = code - '1';
        follow_signal = false;
    } else if (code == VK_SPACE) {
        paused = !paused;
    } else if (code == 'N') {
        paused = true;
        sim->step();
        sync_selection();
    } else if (code == 'R') {
        sim = std::make_unique<patrol::Sandbox>();
        selected = 0;
        follow_signal = false;
        speed_index = 0;
    } else if (code == 'V') {
        routes = !routes;
    } else if (code == 'T') {
        speed_index = (speed_index + 1) % 3;
    } else if (code == 'B') {
        return click(map_area.x + map_area.w / 2, map_area.y + map_area.h / 2);
    } else {
        return false;
    }
    return true;
}

bool Lab::click(int x, int y) {
    if (map_area.contains(x, y)) {
        sim->signal({x - map_area.x, y - map_area.y});
        follow_signal = true;
        // An edit while paused commits exactly one tick, including its events.
        if (paused) key('N');
        return true;
    }
    if (play.contains(x, y)) return key(VK_SPACE);
    if (step.contains(x, y)) return key('N');
    if (reset.contains(x, y)) return key('R');
    if (speed.contains(x, y)) return key('T');
    if (paths.contains(x, y)) return key('V');
    if (ping.contains(x, y)) return key('B');
    for (int i = 0; i < static_cast<int>(patrol::unit_count); ++i) {
        if (tab(i).contains(x, y)) return key('1' + i);
    }
    return false;
}

void Lab::advance(std::chrono::nanoseconds dt) {
    if (paused) return;
    if (speed_index == 1) dt *= 2;
    if (speed_index == 2) dt /= 2;
    if (sim->advance(dt).steps != 0) sync_selection();
}

namespace {

struct Viewport {
    int x, y, w, h;
    static Viewport fit(int w, int h) {
        const auto scale = std::min(double(w) / screen_w, double(h) / screen_h);
        const auto width = std::max(1, static_cast<int>(screen_w * scale));
        const auto height = std::max(1, static_cast<int>(screen_h * scale));
        return {(w - width) / 2, (h - height) / 2, width, height};
    }
};

struct App {
    Lab lab;
    Clock::time_point last{Clock::now()};
    Clock::time_point last_draw{};
    std::unique_ptr<Gdiplus::Bitmap> buffer;

    void tick(HWND window) {
        const auto now = Clock::now();
        const auto dt = std::chrono::duration_cast<std::chrono::nanoseconds>(now - last);
        last = now;
        if (IsIconic(window) || lab.paused) return;
        lab.advance(dt);
        // The inspection window can redraw at 30 Hz independently of the
        // simulation. Avoid consuming an entire CPU core in software drawing.
        if (now - last_draw >= std::chrono::milliseconds(31)) {
            last_draw = now;
            InvalidateRect(window, nullptr, FALSE);
        }
    }

    void draw(HWND window) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        RECT area{};
        GetClientRect(window, &area);
        const auto v = Viewport::fit(area.right, area.bottom);
        if (!buffer || static_cast<int>(buffer->GetWidth()) != v.w ||
            static_cast<int>(buffer->GetHeight()) != v.h) {
            buffer = std::make_unique<Gdiplus::Bitmap>(v.w, v.h, PixelFormat32bppPARGB);
        }
        lab.render(*buffer);
        {
            Gdiplus::Graphics target(dc);
            Gdiplus::SolidBrush backdrop(Gdiplus::Color(255, 10, 15, 21));
            if (v.x > 0) {
                target.FillRectangle(&backdrop, 0, 0, v.x, area.bottom);
                target.FillRectangle(&backdrop, v.x + v.w, 0, v.x + 1, area.bottom);
            }
            if (v.y > 0) {
                target.FillRectangle(&backdrop, 0, 0, area.right, v.y);
                target.FillRectangle(&backdrop, 0, v.y + v.h, area.right, v.y + 1);
            }
            target.DrawImage(buffer.get(), v.x, v.y, v.w, v.h);
        }
        EndPaint(window, &ps);
    }

    LRESULT message(HWND window, UINT msg, WPARAM w, LPARAM l) {
        switch (msg) {
        case WM_CREATE:
            if (!SetTimer(window, 1, 15, nullptr)) return -1;
            return 0;
        case WM_GETMINMAXINFO: {
            auto& limits = *reinterpret_cast<MINMAXINFO*>(l);
            limits.ptMinTrackSize = {900, 600};
            return 0;
        }
        case WM_DPICHANGED: {
            const auto& r = *reinterpret_cast<RECT*>(l);
            SetWindowPos(window, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_TIMER:
            tick(window);
            return 0;
        case WM_KEYDOWN:
            if (!(l & (1L << 30)) && lab.key(static_cast<unsigned>(w))) {
                last = Clock::now();
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN: {
            RECT r{};
            GetClientRect(window, &r);
            const auto v = Viewport::fit(r.right, r.bottom);
            const bool was_button = lab.over_control();
            lab.mouse_x = (GET_X_LPARAM(l) - v.x) * screen_w / v.w;
            lab.mouse_y = (GET_Y_LPARAM(l) - v.y) * screen_h / v.h;
            if (msg == WM_LBUTTONDOWN) {
                if (lab.click(lab.mouse_x, lab.mouse_y)) {
                    last = Clock::now();
                    InvalidateRect(window, nullptr, FALSE);
                }
            } else {
                TRACKMOUSEEVENT watch{sizeof(TRACKMOUSEEVENT), TME_LEAVE, window, 0};
                TrackMouseEvent(&watch);
                const auto cursor = lab.hover(map_area) ? IDC_CROSS :
                                    (lab.over_control() ? IDC_HAND : IDC_ARROW);
                SetCursor(LoadCursorW(nullptr, cursor));
                if (was_button || lab.over_control()) InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            lab.mouse_x = lab.mouse_y = -1;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_PAINT: draw(window); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_DESTROY:
            KillTimer(window, 1);
            PostQuitMessage(0);
            return 0;
        default: return DefWindowProcW(window, msg, w, l);
        }
    }
};

LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app) return DefWindowProcW(window, msg, w, l);
    try {
        return app->message(window, msg, w, l);
    } catch (...) {
        PostQuitMessage(3);
        return 0;
    }
}

int run(HINSTANCE instance, int show, bool test_window) {
    App app;
    WNDCLASSW wc{};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"Sentinel.PatrolLab";
    if (!RegisterClassW(&wc)) return 2;
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const auto fit = Viewport::fit(std::min(1660L, area.right - area.left - 56),
                                   std::min(1040L, area.bottom - area.top - 92));
    RECT bounds{0, 0, fit.w, fit.h};
    AdjustWindowRectEx(&bounds, WS_OVERLAPPEDWINDOW, FALSE, 0);
    const auto w = bounds.right - bounds.left;
    const auto h = bounds.bottom - bounds.top;
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Sentinel Engine    /    中继站 07 · 巡逻沙盘",
        WS_OVERLAPPEDWINDOW, (area.right + area.left - w) / 2, (area.bottom + area.top - h) / 2,
        w, h, nullptr, nullptr, instance, &app);
    if (!window) return 3;
    if (test_window) {
        // Exercise the actual window procedure without displaying a test window.
        SendMessageW(window, WM_KEYDOWN, VK_SPACE, 0);
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(fit.w / 3, fit.h / 3));
        SendMessageW(window, WM_KEYDOWN, 'N', 0);
        SendMessageW(window, WM_PAINT, 0, 0);
        const bool ok = app.lab.paused && app.lab.sim->stats().ticks == 2 &&
            app.lab.sim->entities().size() == 5 && app.buffer;
        DestroyWindow(window);
        return ok ? 0 : 4;
    }
    ShowWindow(window, show);
    UpdateWindow(window);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

bool save_png(Gdiplus::Bitmap& bitmap, const wchar_t* path) {
    UINT count{}, bytes{};
    if (Gdiplus::GetImageEncodersSize(&count, &bytes) != Gdiplus::Ok) return false;
    std::vector<unsigned char> memory(bytes);
    auto* codecs = reinterpret_cast<Gdiplus::ImageCodecInfo*>(memory.data());
    if (Gdiplus::GetImageEncoders(count, bytes, codecs) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < count; ++i) {
        if (std::wcscmp(codecs[i].MimeType, L"image/png") == 0) {
            return bitmap.Save(path, &codecs[i].Clsid) == Gdiplus::Ok;
        }
    }
    return false;
}

int offscreen(const wchar_t* path) {
    Lab ui;
    if (!ui.click(play.x + 1, play.y + 1) || !ui.paused) return 4;
    ui.advance(std::chrono::seconds(1));
    if (ui.sim->stats().ticks != 0) return 5;
    ui.key('N');
    if (ui.sim->stats().ticks != 1) return 6;
    ui.key('R');
    ui.key(VK_SPACE);
    for (int i = 0; i < 50; ++i) ui.advance(std::chrono::milliseconds(100));
    ui.click(map_area.x + 474, map_area.y + 253);
    for (int i = 0; i < 4; ++i) ui.advance(std::chrono::milliseconds(100));
    if (ui.sim->stats().ticks != 324 || ui.sim->entities().size() != 5) return 7;
    Gdiplus::Bitmap bitmap(screen_w, screen_h, PixelFormat32bppPARGB);
    ui.render(bitmap);
    Gdiplus::Color pixel;
    if (bitmap.GetPixel(play.x + 8, play.y + 8, &pixel) != Gdiplus::Ok || pixel.GetG() < 140) return 8;
    if (path && !save_png(bitmap, path)) return 9;
    return 0;
}

int entry(HINSTANCE instance, int show, int argc, wchar_t** args) {
    if (argc == 1) return run(instance, show, false);
    if (argc < 2) return 2;
    const std::wstring_view option(args[1]);
    if (option == L"--smoke" && argc == 2) return offscreen(nullptr);
    if (option == L"--window-test" && argc == 2) return run(instance, show, true);
    if (option == L"--snapshot" && argc == 3) return offscreen(args[2]);
    return 2;
}

} // namespace
} // namespace lab

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return 1;
    int argc{};
    auto* args = CommandLineToArgvW(GetCommandLineW(), &argc);
    int code = 1;
    try {
        if (args) code = lab::entry(instance, show, argc, args);
    } catch (...) {
        code = 10;
    }
    LocalFree(args);
    Gdiplus::GdiplusShutdown(token);
    return code;
}

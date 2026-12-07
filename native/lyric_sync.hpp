#pragma once
#include <windowsx.h>
#include <new>
#include "auto_sync_ui.hpp"
#include "window_owner.hpp"

namespace lyric_sync {
constexpr UINT_PTR subclass = 0x4F434C59;
constexpr int captionEarlier = 10140, captionLater = 10141;
constexpr int saveButton = 46201, footerHeight = 68;

inline UINT attachMessage() {
    static UINT id = RegisterWindowMessageW(L"OneClick.LyricSync.Attach");
    return id;
}

inline int px(HWND window, int dip) {
    return MulDiv(dip, GetDpiForWindow(window), 96);
}

struct Drag {
    HWND player;
    POINT start{};
    int steps = 0;
    bool pressed = false, horizontal = false;
};

inline LRESULT CALLBACK listProc(HWND list, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto& drag = *reinterpret_cast<Drag*>(data);
    switch (msg) {
    case WM_WINDOWPOSCHANGING: {
        auto pos = reinterpret_cast<WINDOWPOS*>(lp);
        if (!(pos->flags & SWP_NOSIZE)) {
            RECT r{};
            GetClientRect(GetParent(list), &r);
            pos->cy = std::min<int>(pos->cy, std::max(0L, r.bottom - px(list,footerHeight) - pos->y));
        }
        break;
    }
    case WM_LBUTTONDOWN:
        drag.start = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        drag.steps = 0;
        drag.horizontal = false;
        SetCapture(list);
        drag.pressed = true;
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
        if (drag.pressed && (msg == WM_LBUTTONUP || (wp & MK_LBUTTON))) {
            int dx = GET_X_LPARAM(lp) - drag.start.x;
            int dy = GET_Y_LPARAM(lp) - drag.start.y;
            int stepWidth = std::max(1, px(list, 32));
            if (!drag.horizontal && abs(dy) > px(list, 8) && abs(dy) > abs(dx)) {
                drag.pressed = false;
                if (GetCapture() == list) ReleaseCapture();
                DefSubclassProc(list, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(drag.start.x, drag.start.y));
                break;
            }
            if (!drag.horizontal && abs(dx) >= stepWidth) drag.horizontal = true;
            if (drag.horizontal) {
                int steps = dx / stepWidth;
                int delta = steps - drag.steps;
                drag.steps = steps;
                for (int i = 0; i < abs(delta); ++i)
                    SendMessageW(drag.player, WM_COMMAND, delta > 0 ? captionLater : captionEarlier, 0);
                if (msg == WM_LBUTTONUP) {
                    drag.pressed = drag.horizontal = false;
                    if (GetCapture() == list) ReleaseCapture();
                }
                return 0;
            }
            if (msg == WM_MOUSEMOVE) return 0;
            drag.pressed = false;
            if (GetCapture() == list) ReleaseCapture();
            DefSubclassProc(list, WM_LBUTTONDOWN, wp | MK_LBUTTON, MAKELPARAM(drag.start.x, drag.start.y));
        }
        if (msg == WM_LBUTTONUP) drag.pressed = false;
        break;
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED:
        drag.pressed = drag.horizontal = false;
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(list, listProc, id);
        delete &drag;
        break;
    }
    return DefSubclassProc(list, msg, wp, lp);
}

struct Footer {
    HWND list, hint, save, player, automatic;
    align_ui::Job job;
};

inline void layout(HWND area, const Footer& f) {
    RECT r{};
    GetClientRect(area, &r);
    const int width = r.right, height = r.bottom;
    const int pad = px(area, 4), row = std::min(height, px(area, 32));
    const int footer = std::min(height, px(area, footerHeight));
    const int button = std::min(width / 2, px(area, 108));
    const int automatic = std::min(width/3,px(area,92));
    SetWindowPos(f.list, nullptr, 0, 0, width, height - footer, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(f.hint, nullptr, pad, height - footer + pad, std::max(0, width - 2 * pad), std::max(0, footer - row - pad), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(f.automatic,nullptr,std::max(0,width-button-automatic-2*pad),height-row+pad,automatic,std::max(0,row-2*pad),SWP_NOZORDER|SWP_NOACTIVATE);
    SetWindowPos(f.save, nullptr, std::max(0,width - button - pad), height - row + pad,
                 button, std::max(0,row - 2 * pad), SWP_NOZORDER | SWP_NOACTIVATE);
}

inline LRESULT CALLBACK areaProc(HWND area, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto& footer = *reinterpret_cast<Footer*>(data);
    if(msg==WM_COMMAND && reinterpret_cast<HWND>(lp)==footer.automatic && HIWORD(wp)==BN_CLICKED){
        if(footer.job.process){SetEvent(footer.job.cancel);SetWindowTextW(footer.hint,L"正在取消…");}
        else try{
            auto state=subtitle_memory::stateOf(footer.player);
            if(state && (state->busy || subtitle_memory::active))throw std::runtime_error("正在恢复字幕偏移，请稍后微调");
            auto file=state?subtitle_memory::sourceFile(footer.player,*state):oc::fs::path{};
            if(file.empty())throw std::runtime_error("请将当前外挂 SRT 拖入播放器再对轴");
            if(!footer.job.start(area,footer.player,file))throw std::runtime_error("自动微调组件启动失败");
            SetWindowTextW(footer.automatic,L"取消微调");
            auto hint=L"当前"+subtitle_memory::describe(footer.job.baseOffset)+L"，正在前后 5 秒内微调…";
            SetWindowTextW(footer.hint,hint.c_str());
        }catch(const std::exception& e){SetWindowTextW(footer.hint,oc::wide(e.what()).c_str());}
        return 0;
    }
    if(msg==align_ui::finished() && wp==footer.job.token){
        footer.job.clear();SetWindowTextW(footer.automatic,L"自动微调…");return 0;
    }
    if(msg==WM_COPYDATA && lp && wp && wp==footer.job.token){
        auto* c=reinterpret_cast<COPYDATASTRUCT*>(lp);
        if(c->dwData==align_ui::reloadId){try{return align_ui::apply(footer.player,*c,footer.job);}catch(...){return 0;}}
    }
    if (msg == WM_SIZE || msg == WM_DPICHANGED_AFTERPARENT) {
        auto result = DefSubclassProc(area, msg, wp, lp);
        layout(area, footer);
        return result;
    }
    if (msg == WM_COMMAND && reinterpret_cast<HWND>(lp) == footer.save && HIWORD(wp) == BN_CLICKED) {
        HWND hint=footer.hint,player=footer.player;
        try{SetWindowTextW(hint,subtitle_memory::saveManual(player).c_str());}
        catch(const std::exception& e){SetWindowTextW(hint,oc::wide(e.what()).c_str());}
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(area, areaProc, id);
        delete &footer;
    }
    return DefSubclassProc(area, msg, wp, lp);
}

inline void attach(HWND dialog, HWND player) {
    HWND area = GetDlgItem(dialog, 2426), list = GetDlgItem(area, 3242);
    if (!area || !list || !IsWindow(player) || GetDlgItem(area, saveButton)) return;
    subtitle_window::bindToPlayer(dialog);
    subtitle_memory::attach(player);
    auto* drag = new(std::nothrow) Drag{player};
    if (!drag || !SetWindowSubclass(list, listProc, subclass, reinterpret_cast<DWORD_PTR>(drag))) {
        delete drag;
        return;
    }
    HWND hint = CreateWindowExW(0, L"STATIC", L"先手动调近字幕，再点自动微调（前后 5 秒）", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                               0,0,0,0,area,reinterpret_cast<HMENU>(align_ui::hintId),GetModuleHandleW(nullptr),nullptr);
    HWND automatic=CreateWindowExW(0,L"BUTTON",L"自动微调…",WS_CHILD|WS_VISIBLE|WS_TABSTOP,
                                  0,0,0,0,area,reinterpret_cast<HMENU>(align_ui::buttonId),GetModuleHandleW(nullptr),nullptr);
    HWND save = CreateWindowExW(0, L"BUTTON", L"记住偏移", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                               0,0,0,0,area,reinterpret_cast<HMENU>(saveButton),GetModuleHandleW(nullptr),nullptr);
    auto* footer = new(std::nothrow) Footer{list, hint, save, player, automatic, {}};
    if (!hint || !save || !automatic || !footer || !SetWindowSubclass(area, areaProc, subclass, reinterpret_cast<DWORD_PTR>(footer))) {
        if (automatic) DestroyWindow(automatic);
        if (hint) DestroyWindow(hint);
        if (save) DestroyWindow(save);
        delete footer;
        RemoveWindowSubclass(list, listProc, subclass);
        delete drag;
        return;
    }
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(dialog, WM_GETFONT, 0, 0));
    if (!font) font = reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    for (HWND control : {hint, save, automatic}) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    layout(area, *footer);
}
}

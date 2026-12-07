#include "core.hpp"
#include <commctrl.h>
#include "lyric_sync.hpp"
#include "search_status.hpp"
extern "C" __declspec(dllexport) LRESULT CALLBACK PanelHook(int code,WPARAM wp,LPARAM lp){
    if(code>=0 && wp==PM_REMOVE){
        auto msg=reinterpret_cast<MSG*>(lp);
        if(msg->message==subtitle_memory::refreshMessage() && !msg->wParam){subtitle_memory::attach(msg->hwnd);msg->wParam=1;}
        else if(msg->message==lyric_sync::attachMessage()){lyric_sync::attach(msg->hwnd,(HWND)msg->wParam);msg->message=WM_NULL;}
        else if(msg->message==search_status::attachMessage()){search_status::attach(msg->hwnd);msg->message=WM_NULL;}
        else if(msg->message==subtitle_window::attachMessage()){subtitle_window::attachPlayer(msg->hwnd,reinterpret_cast<HWND>(msg->wParam));msg->message=WM_NULL;}
        else if(msg->message==subtitle_window::detachMessage()){subtitle_window::detachPlayer(msg->hwnd,reinterpret_cast<HWND>(msg->wParam));msg->message=WM_NULL;}

    }
    return CallNextHookEx(nullptr,code,wp,lp);
}

#include "core.hpp"
#include <commctrl.h>
#include "search_status.hpp"
extern "C" __declspec(dllexport) LRESULT CALLBACK PanelHook(int code,WPARAM wp,LPARAM lp){
    if(code>=0 && wp==PM_REMOVE){
        auto msg=reinterpret_cast<MSG*>(lp);
        if(msg->message==search_status::attachMessage()){search_status::attach(msg->hwnd);msg->message=WM_NULL;}
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}

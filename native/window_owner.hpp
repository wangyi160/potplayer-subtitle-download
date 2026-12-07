#pragma once

namespace subtitle_window {
inline constexpr wchar_t ownerKey[]=L"PotPlayer.SubtitleDialog.Player";
inline UINT attachMessage(){static UINT m=RegisterWindowMessageW(L"PotPlayer.SubtitleDialog.AttachPlayer");return m;}
inline UINT detachMessage(){static UINT m=RegisterWindowMessageW(L"PotPlayer.SubtitleDialog.DetachPlayer");return m;}
inline UINT changedMessage(){static UINT m=RegisterWindowMessageW(L"PotPlayer.SubtitleDialog.PlayerChanged");return m;}
inline void keepAbovePlayer(HWND dialog){
    HWND player=reinterpret_cast<HWND>(GetPropW(dialog,ownerKey));
    if(!player || !IsWindow(player) || IsIconic(player) || !IsWindowVisible(player) || !IsWindowVisible(dialog))return;
    HWND previous=GetWindow(player,GW_HWNDPREV);
    HWND position=previous;
    for(unsigned n=0;position && n<4096;++n,position=GetWindow(position,GW_HWNDPREV))if(position==dialog)return;
    // Preserve other applications' ordering; insert immediately above the player.
    SetWindowPos(dialog,previous?previous:HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
}
inline LRESULT CALLBACK playerProc(HWND player,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
    if(msg==WM_NCDESTROY){RemoveWindowSubclass(player,playerProc,id);return DefSubclassProc(player,msg,wp,lp);}
    LRESULT result=DefSubclassProc(player,msg,wp,lp);
    if(msg==WM_WINDOWPOSCHANGED || msg==WM_SIZE || (msg==WM_ACTIVATE && LOWORD(wp)!=WA_INACTIVE)){
        HWND dialog=reinterpret_cast<HWND>(data);
        if(GetPropW(dialog,ownerKey)==player)PostMessageW(dialog,changedMessage(),0,0);
    }
    return result;
}
inline void attachPlayer(HWND player,HWND dialog){
    // Each tool window keeps its own subscription, so search and alignment coexist.
    if(IsWindow(dialog))SetWindowSubclass(player,playerProc,reinterpret_cast<UINT_PTR>(dialog),reinterpret_cast<DWORD_PTR>(dialog));
}
inline void detachPlayer(HWND player,HWND dialog){
    RemoveWindowSubclass(player,playerProc,reinterpret_cast<UINT_PTR>(dialog));
}
inline LRESULT CALLBACK dialogProc(HWND dialog,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
    if(msg==changedMessage()){keepAbovePlayer(dialog);return 0;}
    if(msg==WM_NCDESTROY){
        HWND player=reinterpret_cast<HWND>(GetPropW(dialog,ownerKey));
        RemovePropW(dialog,ownerKey);RemoveWindowSubclass(dialog,dialogProc,id);
        if(player)PostMessageW(player,detachMessage(),reinterpret_cast<WPARAM>(dialog),0);
    }
    return DefSubclassProc(dialog,msg,wp,lp);
}
inline void bindToPlayer(HWND dialog){
    if(!SetWindowSubclass(dialog,dialogProc,0x53554F44,0))return;
    struct Owner {DWORD pid;HWND player=nullptr;};
    DWORD pid=0;GetWindowThreadProcessId(dialog,&pid);
    Owner owner{pid};
    EnumWindows([](HWND window,LPARAM data)->BOOL{
        auto& owner=*reinterpret_cast<Owner*>(data);
        DWORD pid=0;GetWindowThreadProcessId(window,&pid);
        if(pid!=owner.pid)return TRUE;
        wchar_t name[64]{};GetClassNameW(window,name,64);
        if(wcscmp(name,L"PotPlayer64")==0){owner.player=window;return FALSE;}
        return TRUE;
    },reinterpret_cast<LPARAM>(&owner));
    // An owned top-level window stays above its player and follows minimization.
    // Keep the native dialog type; ownership does not make it a child control.
    if(owner.player && GetWindow(dialog,GW_OWNER)!=owner.player){
        SetWindowLongPtrW(dialog,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(owner.player));
    }
    if(owner.player && GetWindow(dialog,GW_OWNER)==owner.player){
        SetPropW(dialog,ownerKey,owner.player);
        keepAbovePlayer(dialog);
    }
}
}

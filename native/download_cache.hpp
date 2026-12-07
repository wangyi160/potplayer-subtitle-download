#pragma once
#include "core.hpp"
namespace download_cache {
inline constexpr wchar_t key[]=L"PotPlayer.SubtitleDownload.Batch";
inline oc::fs::path file(DWORD pid,UINT_PTR ticket){
    return oc::env(L"TEMP")/(L"PotPlayerSubtitleBatch-"+std::to_wstring(pid)+L"-"+std::to_wstring(ticket)+L".tmp");
}
inline bool valid(const std::string& id){
    return !id.empty() && id.size()<=4096 && id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==std::string::npos;
}
inline std::string read(DWORD pid,const std::string& id){
    std::string missing=R"({"code":409,"body":""})";
    if(!valid(id))return missing;
    struct Find{DWORD pid;HWND dialog=nullptr;UINT_PTR ticket=0;} found{pid};
    EnumWindows([](HWND h,LPARAM value)->BOOL{
        auto& f=*reinterpret_cast<Find*>(value);DWORD owner=0;GetWindowThreadProcessId(h,&owner);
        if(owner==f.pid && GetDlgItem(h,3242) && GetDlgItem(h,3033)){
            auto ticket=reinterpret_cast<UINT_PTR>(GetPropW(h,key));
            if(ticket){f.dialog=h;f.ticket=ticket;return FALSE;}
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&found));
    if(!found.ticket)return missing;
    auto data=oc::json(file(pid,found.ticket));
    if(reinterpret_cast<UINT_PTR>(GetPropW(found.dialog,key))!=found.ticket)return missing;
    return data.contains(id)?data.at(id).dump():missing;
}
}

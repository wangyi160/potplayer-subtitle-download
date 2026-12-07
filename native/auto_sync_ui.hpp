#pragma once
#include <shellapi.h>
#include <shlobj.h>
#include "subtitle_memory.hpp"

namespace align_ui {
constexpr int buttonId=46202,hintId=46203;
constexpr ULONG_PTR reloadId=0x4F435341;
inline UINT finished(){static UINT m=RegisterWindowMessageW(L"OneClick.AutoSync.Finished");return m;}
inline std::wstring eventName(DWORD pid,UINT_PTR token){return L"Local\\PotPlayerOneClick.Align."+std::to_wstring(pid)+L"."+std::to_wstring(token);}
struct Job {
    HWND area=nullptr;
    HANDLE cancel=nullptr,process=nullptr,wait=nullptr;
    UINT_PTR token=0;
    int baseOffset=0;
    static void CALLBACK exited(void* p,BOOLEAN){
        auto* j=static_cast<Job*>(p);PostMessageW(j->area,finished(),j->token,0);
    }
    void clear(){
        if(cancel)SetEvent(cancel);
        if(wait)UnregisterWaitEx(wait,INVALID_HANDLE_VALUE);
        if(process)CloseHandle(process);
        if(cancel)CloseHandle(cancel);
        wait=process=cancel=nullptr;
        if(area)RemovePropW(area,L"OneClick.AutoSync.Job");
        area=nullptr;token=0;
    }
    ~Job(){clear();}
    bool start(HWND owner,HWND player,const oc::fs::path& subtitle){
        subtitle_memory::Query delay{player,nullptr,subtitle_memory::Action::readDelay,0};
        if(!subtitle_memory::query(delay))throw std::runtime_error("无法读取当前字幕偏移");
        baseOffset=delay.ms;
        HMODULE module=nullptr;
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&finished),&module))return false;
        wchar_t file[32768];auto n=GetModuleFileNameW(module,file,32768);if(!n||n==32768)return false;
        std::wstring dir(file,n);dir.resize(dir.find_last_of(L"\\/")+1);
        auto exe=dir+L"subtitle-tools.exe";
        LARGE_INTEGER stamp;QueryPerformanceCounter(&stamp);token=stamp.QuadPart;area=owner;
        cancel=CreateEventW(nullptr,TRUE,FALSE,eventName(GetCurrentProcessId(),token).c_str());
        if(!cancel)return false;
        if(!SetPropW(area,L"OneClick.AutoSync.Job",reinterpret_cast<HANDLE>(token))){clear();return false;}
        auto cmd=oc::command({exe,L"sync-subtitle",std::to_wstring(reinterpret_cast<UINT_PTR>(player)),
                 std::to_wstring(reinterpret_cast<UINT_PTR>(area)),std::to_wstring(token),subtitle.wstring(),
                 std::to_wstring(baseOffset)});
        STARTUPINFOW si{sizeof si};PROCESS_INFORMATION pi{};
        if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,dir.c_str(),&si,&pi)){clear();return false;}
        process=pi.hProcess;CloseHandle(pi.hThread);
        if(!RegisterWaitForSingleObject(&wait,process,exited,this,INFINITE,WT_EXECUTEONLYONCE)){clear();return false;}
        return true;
    }
};
inline bool apply(HWND player,const COPYDATASTRUCT& c,const Job& job){
    if(!job.cancel || WaitForSingleObject(job.cancel,0)!=WAIT_TIMEOUT)return false;
    if(!c.lpData || c.cbData<4 || c.cbData>65536 || c.cbData%2)return false;
    auto raw=static_cast<const wchar_t*>(c.lpData);
    if(raw[c.cbData/2-1] || wcsnlen(raw,c.cbData/2)!=c.cbData/2-1)return false;
    std::wstring payload(raw);
    auto delim=payload.find(L'\n',65);
    if(payload.size()<67 || payload[64]!=L'\n' || delim==std::wstring::npos)return false;
    auto key=oc::utf8(payload.substr(0,64));
    auto number=payload.substr(65,delim-65);
    size_t used=0;int ms=std::stoi(number,&used);
    auto file=payload.substr(delim+1);
    if(used!=number.size() || subtitle_memory::identity(file)!=key)return false;
    if(std::abs(int64_t(ms)-job.baseOffset)>5000)return false;
    auto state=subtitle_memory::stateOf(player);
    if(!state || state->busy)return false;
    state->busy=true;
    struct Reset{bool& busy;~Reset(){busy=false;}} reset{state->busy};
    auto source=subtitle_memory::sourceFile(player,*state);
    if(source.empty() || subtitle_memory::identity(source)!=key)return false;
    subtitle_memory::Query delay{player,nullptr,subtitle_memory::Action::readDelay,0};
    if(!subtitle_memory::query(delay) || delay.ms!=job.baseOffset)return false;
    if(!subtitle_memory::setDelay(player,ms))return false;
    subtitle_memory::remember(key,ms);
    state->managed=true;
    return true;
}
}

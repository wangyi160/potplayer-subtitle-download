#include "player_windows.hpp"
#include <commctrl.h>
#include <wincrypt.h>
#include "auto_sync_job.hpp"
#include "search_report.hpp"
#include "download_cache.hpp"

namespace {
constexpr UINT refreshMessage=WM_APP+121;
DWORD eventThread=0;
void CALLBACK windowEvent(HWINEVENTHOOK,DWORD,HWND h,LONG object,LONG,DWORD,DWORD){
    if(h && (object==OBJID_WINDOW || object==OBJID_CLIENT))PostThreadMessageW(eventThread,refreshMessage,(WPARAM)h,0);
}
std::wstring mutexName(DWORD pid){return L"Local\\PotPlayer.SubtitleTools."+std::to_wstring(pid);}
std::wstring queryParameter(const std::wstring& encoded){
    if(encoded.empty() || encoded.size()>4096 || encoded.find_first_not_of(
        L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-%.~+")!=std::wstring::npos)
        throw std::runtime_error("字幕查询参数无效");
    return encoded;
}
std::wstring searchTerm(const std::wstring& encoded){
    DWORD n=0;
    if(encoded.empty() || encoded.size()>1024 || !CryptStringToBinaryW(encoded.c_str(),encoded.size(),CRYPT_STRING_BASE64,nullptr,&n,nullptr,nullptr) || !n || n>512)
        throw std::runtime_error("请输入有效片名");
    std::vector<BYTE> bytes(n);
    if(!CryptStringToBinaryW(encoded.c_str(),encoded.size(),CRYPT_STRING_BASE64,bytes.data(),&n,nullptr,nullptr))throw std::runtime_error("片名编码无效");
    constexpr wchar_t digits[]=L"0123456789ABCDEF";std::wstring out;
    for(BYTE c:bytes){
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')out+=c;
        else{out+=L'%';out+=digits[c>>4];out+=digits[c&15];}
    }
    return out;
}
std::string base64(const std::string& bytes){
    if(bytes.empty())return {};
    DWORD n=0;DWORD flags=CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF;
    if(!CryptBinaryToStringA((const BYTE*)bytes.data(),bytes.size(),flags,nullptr,&n))throw std::runtime_error("字幕响应过大");
    std::string out(n,'\0');
    if(!CryptBinaryToStringA((const BYTE*)bytes.data(),bytes.size(),flags,out.data(),&n))throw std::runtime_error("字幕响应编码失败");
    out.resize(n);return out;
}
std::string serviceResponse(const Json& addon,const std::vector<std::wstring>& args){
    int status=0;std::string body;
    try{
        auto config=json(path(addon.at("settings"))/L"subtitle-service.json");
        auto url=wide(config.at("url").get<std::string>());
        while(!url.empty() && url.back()==L'/')url.pop_back();
        if(args[1]==L"service-health" && args.size()==2)url+=L"/health";
        else if(args.size()==3 && args[1]==L"service-search")url+=L"/v1/search?q="+searchTerm(args[2]);
        else if(args.size()==3 && args[1]==L"service-download")url+=L"/v1/download?id="+queryParameter(args[2]);
        else throw std::runtime_error("字幕服务命令无效");
        Http http;http.open(url,L"GET",true);
        DWORD noRedirects=WINHTTP_DISABLE_REDIRECTS;
        if(!WinHttpSetOption(http.request,WINHTTP_OPTION_DISABLE_FEATURE,&noRedirects,sizeof noRedirects))throw std::runtime_error("无法配置字幕服务请求");
        WinHttpSetTimeouts(http.request,5000,6000,10000,40000);
        status=http.start();
        if(status==200)body=base64(http.all());
    }catch(const std::exception&){status=0;}
    return Json{{"code",status},{"body",body}}.dump();
}
std::string clickResponse(const Json& addon,const std::vector<std::wstring>& args){
    const auto pid=parent_pid();
    auto dialog=reinterpret_cast<HWND>(std::stoull(args[2]));
    const auto ticket=static_cast<UINT_PTR>(std::stoull(args[3]));
    const auto active=[&]{return ticket && pidof(dialog)==pid &&
        reinterpret_cast<UINT_PTR>(GetPropW(dialog,search_intent::pending))==ticket;};
    const std::string cancelled=R"({"code":409,"body":""})";
    if(!active())return cancelled;
    NamedLock guard(L"Local\\"+search_intent::name(pid,ticket));
    if(!active())return cancelled;
    Handle file(search_intent::openResult(pid,ticket,false));
    if(file.h==INVALID_HANDLE_VALUE)return cancelled;
    DWORD size=0,count=0;
    std::string response;
    if(ReadFile(file,&size,sizeof size,&count,nullptr) && count==sizeof size && size && size<=48*1024*1024){
        response.resize(size);
        if(!ReadFile(file,response.data(),size,&count,nullptr) || count!=size)response.clear();
    }
    if(response.empty()){
        response=serviceResponse(addon,{args[0],args[1],args[4]});
        if(!active())return cancelled;
        // Publish the length last. An interrupted writer cannot leave a partial result marked complete.
        size=static_cast<DWORD>(response.size());
        if(SetFilePointer(file,sizeof size,nullptr,FILE_BEGIN)==INVALID_SET_FILE_POINTER ||
           !WriteFile(file,response.data(),size,&count,nullptr) || count!=size ||
           SetFilePointer(file,0,nullptr,FILE_BEGIN)==INVALID_SET_FILE_POINTER ||
           !WriteFile(file,&size,sizeof size,&count,nullptr) || count!=sizeof size)
            throw std::runtime_error("无法暂存本次字幕搜索结果");
    }
    return active()?response:cancelled;
}
struct Watch {
    DWORD pid;
    HWND main=nullptr,search=nullptr,lyrics=nullptr;
    fs::path media;
    HMODULE dll=nullptr;
    std::map<DWORD,HHOOK> hooks;
    HWINEVENTHOOK events=nullptr;
    ~Watch(){if(events)UnhookWinEvent(events);for(auto pair:hooks)UnhookWindowsHookEx(pair.second);if(dll)FreeLibrary(dll);}
    void connect(HWND h){
        auto tid=GetWindowThreadProcessId(h,nullptr);
        if(hooks.count(tid))return;
        auto hook=SetWindowsHookExW(WH_GETMESSAGE,(HOOKPROC)GetProcAddress(dll,"PanelHook"),dll,tid);
        if(!hook)throw std::runtime_error("无法连接字幕窗口");
        hooks.emplace(tid,hook);
    }
    void refresh(bool changed){
        HWND foundSearch=nullptr,foundLyrics=nullptr,foundMain=nullptr;
        for(HWND h:windows())if(pidof(h)==pid){
            if(cls(h)==L"PotPlayer64")foundMain=h;
            if(GetDlgItem(h,3033)&&GetDlgItem(h,3026)&&GetDlgItem(h,3242))foundSearch=h;
            if(GetDlgItem(GetDlgItem(h,2426),3242))foundLyrics=h;
        }
        if(foundSearch && search!=foundSearch){
            connect(foundSearch);PostMessageW(foundSearch,RegisterWindowMessageW(L"SubtitleDownload.CatSearch.Attach"),0,0);
            if(foundMain){connect(foundMain);PostMessageW(foundMain,RegisterWindowMessageW(L"PotPlayer.SubtitleDialog.AttachPlayer"),reinterpret_cast<WPARAM>(foundSearch),0);}
        }
        if(foundLyrics && foundMain && (lyrics!=foundLyrics || main!=foundMain)){
            connect(foundLyrics);PostMessageW(foundLyrics,RegisterWindowMessageW(L"OneClick.LyricSync.Attach"),(WPARAM)foundMain,0);
            connect(foundMain);PostMessageW(foundMain,RegisterWindowMessageW(L"PotPlayer.SubtitleDialog.AttachPlayer"),reinterpret_cast<WPARAM>(foundLyrics),0);
        }
        if(foundMain && (changed || foundMain!=main || media.empty())){
            auto next=media_path(pid,text(foundMain));
            if(!next.empty() && (next!=media || foundMain!=main)){connect(foundMain);PostMessageW(foundMain,RegisterWindowMessageW(L"OneClick.SubtitleOffset.Refresh"),0,0);}
            media=next;
        }
        main=foundMain;search=foundSearch;lyrics=foundLyrics;
    }
    int run(){
        Handle guard(CreateMutexW(nullptr,FALSE,mutexName(pid).c_str()));
        if(!guard.h || GetLastError()==ERROR_ALREADY_EXISTS)return 0;
        Handle process(OpenProcess(SYNCHRONIZE,FALSE,pid));if(!process.h)return 0;
        dll=LoadLibraryExW((self().parent_path()/L"SubtitleToolsPanel.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!dll)throw std::runtime_error("找不到字幕对轴组件");
        eventThread=GetCurrentThreadId();MSG m;PeekMessageW(&m,nullptr,0,0,PM_NOREMOVE);
        events=SetWinEventHook(EVENT_OBJECT_CREATE,EVENT_OBJECT_NAMECHANGE,nullptr,windowEvent,pid,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
        refresh(true);
        while(MsgWaitForMultipleObjects(1,&process.h,FALSE,INFINITE,QS_ALLINPUT)==WAIT_OBJECT_0+1){
            bool pending=false,changed=false;
            while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){
                if(m.message==refreshMessage){pending=true;changed|=(HWND)m.wParam==main || cls((HWND)m.wParam)==L"PotPlayer64";}
                else{TranslateMessage(&m);DispatchMessageW(&m);}
            }
            if(pending)refresh(changed);
        }
        return 0;
    }
};
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
    try{
        int argc=0;auto av=CommandLineToArgvW(GetCommandLineW(),&argc);
        std::vector<std::wstring> args(av,av+argc);LocalFree(av);if(args.size()<2)return 2;
        auto addon=json(self().parent_path()/L"addon.json");
        if(args[1]==L"service-health" || args[1]==L"service-search" || args[1]==L"service-download"){
            stdout_text(args[1]==L"service-search" && args.size()==5?clickResponse(addon,args):serviceResponse(addon,args));
            return 0;
        }
        DWORD pid=args[1]==L"watch" && args.size()==3?std::stoul(args[2]):parent_pid();
        if(lower(process_path(pid).wstring())!=lower((path(addon.at("player"))/L"PotPlayerMini64.exe").wstring()))return 3;
        if(args[1]==L"service-download-cached" && args.size()==3){stdout_text(download_cache::read(pid,utf8(args[2])));return 0;}
        if(args[1]==L"watch"){Watch watch{pid};return watch.run();}
        if(args[1]==L"bootstrap"){
            Handle existing(OpenMutexW(SYNCHRONIZE,FALSE,mutexName(pid).c_str()));
            if(!existing.h)start_hidden({self().wstring(),L"watch",std::to_wstring(pid)});
            stdout_text("{}");return 0;
        }
        if(args[1]==L"sync-subtitle")return autosync::job(args,pid,addon);
        if(args[1]==L"cat-search-begin" || args[1]==L"cat-search-report")return cat_report(args,pid);
        return 2;
    }catch(const std::exception& e){try{save(local()/L"Native/subtitle-tools-error.json",{{"error",e.what()}});}catch(...){}return 1;}
}

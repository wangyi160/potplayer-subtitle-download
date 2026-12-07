#pragma once
#include "player_windows.hpp"
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <memory>

namespace subtitle_memory {
using oc::fs::path;
inline UINT refreshMessage(){static UINT m=RegisterWindowMessageW(L"OneClick.SubtitleOffset.Refresh");return m;}
inline path directory(){return oc::local()/L"Native/SubtitleSync/Offsets";}
inline path legacyDirectory(){return oc::env(L"LOCALAPPDATA")/L"PotPlayerOneClick/Native/SubtitleSync/Offsets";}
inline std::string identity(const path& file){
    if(oc::lower(file.extension().wstring())!=L".srt" || !oc::fs::is_regular_file(file) || oc::fs::file_size(file)>32*1024*1024)
        throw std::runtime_error("当前没有可记忆的外挂 SRT 字幕");
    return oc::hash_data(oc::read(file));
}
inline path record(const std::string& key){return directory()/(oc::wide(key)+L".json");}
inline void remember(const std::string& key,int ms){oc::save(record(key),{{"offset_ms",ms}});}
inline std::wstring value(HWND w){
    int n=GetWindowTextLengthW(w);
    if(n<=0 || n>=32768)return {};
    std::wstring s(n+1,L'\0');s.resize(GetWindowTextW(w,s.data(),n+1));return s;
}

struct Fields {std::wstring name,folder;};
inline BOOL CALLBACK readField(HWND h,LPARAM data){
    auto& fields=*reinterpret_cast<Fields*>(data);
    wchar_t cls[64]{};GetClassNameW(h,cls,64);
    if(!_wcsicmp(cls,L"Edit") && GetDlgCtrlID(h)==1001)fields.name=value(h);
    if(!_wcsicmp(cls,L"ToolbarWindow32")){
        auto label=value(h);
        for(size_t i=0;i<label.size();++i){
            if((i+2<label.size() && iswalpha(label[i]) && label[i+1]==L':' && label[i+2]==L'\\') ||
               label.compare(i,2,L"\\\\")==0){fields.folder=label.substr(i);break;}
        }
    }
    return TRUE;
}
enum class Action {readDelay,setDelay};
struct Query {HWND player,dialog=nullptr;Action action;int ms;bool ok=false,issuing=false;};
inline thread_local Query* active=nullptr;
inline UINT inspectMessage(){static UINT m=RegisterWindowMessageW(L"OneClick.SubtitleOffset.ReadNative");return m;}
inline LRESULT CALLBACK dialogProc(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
    if(m==WM_WINDOWPOSCHANGING && active && active->dialog==h){
        auto& pos=*reinterpret_cast<WINDOWPOS*>(lp);
        pos.flags=(pos.flags&~SWP_SHOWWINDOW)|SWP_NOACTIVATE;
    }
    if(m==inspectMessage() && active && active->dialog==h){
        auto& q=*active;
        int closeId=IDCANCEL;
        try{
            if(HWND edit=GetDlgItem(h,3069); edit && GetDlgItem(h,3259) && GetDlgItem(h,3021)){
                if(q.action==Action::setDelay){
                    auto text=std::to_wstring(q.ms);
                    q.ok=SetWindowTextW(edit,text.c_str()) && value(edit)==text;
                    if(q.ok)closeId=IDOK;
                }else{
                    auto s=value(edit);size_t used=0;int ms=std::stoi(s,&used);
                    if(used==s.size()){q.ms=ms;q.ok=true;}
                }
            }
        }catch(...){q.ok=false;}
        PostMessageW(h,WM_COMMAND,closeId,reinterpret_cast<LPARAM>(GetDlgItem(h,closeId)));
        return 0;
    }
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,dialogProc,id);
    return DefSubclassProc(h,m,wp,lp);
}
inline bool dialogWindow(HWND h){
    wchar_t cls[32]{};GetClassNameW(h,cls,32);return !wcscmp(cls,L"#32770");
}
inline void takeDialog(HWND h){
    if(active->dialog || !dialogWindow(h))return;
    if(!GetDlgItem(h,3069) || !GetDlgItem(h,3259) || !GetDlgItem(h,3021))return;
    active->dialog=h;
    if(SetWindowSubclass(h,dialogProc,1,0))PostMessageW(h,inspectMessage(),0,0);
    else PostMessageW(h,WM_CLOSE,0,0);
}
inline LRESULT CALLBACK onInit(int code,WPARAM wp,LPARAM lp){
    if(code>=0 && active){
        auto& msg=*reinterpret_cast<CWPRETSTRUCT*>(lp);
        if(msg.message==WM_INITDIALOG && GetAncestor(msg.hwnd,GA_ROOT)==msg.hwnd)takeDialog(msg.hwnd);
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
inline LRESULT CALLBACK onActivate(int code,WPARAM wp,LPARAM lp){
    if(code==HCBT_ACTIVATE && active){
        HWND h=reinterpret_cast<HWND>(wp);
        if(!active->dialog && GetAncestor(h,GA_ROOTOWNER)==GetAncestor(active->player,GA_ROOTOWNER))takeDialog(h);
        if(h==active->dialog)return 1;
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
inline bool query(Query& q){
    if(active || GetWindowThreadProcessId(q.player,nullptr)!=GetCurrentThreadId() || !IsWindow(q.player))return false;
    auto hook=SetWindowsHookExW(WH_CBT,onActivate,nullptr,GetCurrentThreadId());
    auto init=SetWindowsHookExW(WH_CALLWNDPROCRET,onInit,nullptr,GetCurrentThreadId());
    if(!hook || !init){if(hook)UnhookWindowsHookEx(hook);if(init)UnhookWindowsHookEx(init);return false;}
    active=&q;q.issuing=true;
    SendMessageW(q.player,WM_COMMAND,10865,0);
    active=nullptr;UnhookWindowsHookEx(hook);UnhookWindowsHookEx(init);
    return q.ok;
}
inline bool setDelay(HWND player,int ms){
    Query set{player,nullptr,Action::setDelay,ms},read{player,nullptr,Action::readDelay,0};
    return query(set) && query(read) && read.ms==ms;
}
inline std::wstring describe(int ms){
    wchar_t s[64];swprintf_s(s,L"%s %.3f 秒",ms<0?L"提前":L"延后",std::abs(static_cast<double>(ms))/1000.);return ms?s:L"0 秒";
}
struct PlayerState {bool managed=false,queued=false,busy=false,unknown=false,initialized=false;path media,file;};
constexpr wchar_t stateKey[]=L"OneClick.SubtitleOffset.State";
using StatePtr=std::shared_ptr<PlayerState>;
inline StatePtr stateOf(HWND h){
    auto p=static_cast<StatePtr*>(GetPropW(h,stateKey));return p?*p:StatePtr{};
}
inline path sourceFile(HWND player,PlayerState& state){
    auto media=media_path(GetCurrentProcessId(),oc::text(player));
    if(media.empty())return {};
    if(!state.initialized || state.media!=media){
        bool first=!state.initialized;
        state.initialized=true;state.media=media;state.file.clear();state.unknown=false;
        if(first){
            int count=0;auto args=CommandLineToArgvW(GetCommandLineW(),&count);
            path sub;bool same=false;
            if(args){for(int i=1;i<count;++i){
                std::wstring arg=args[i];std::error_code ec;
                if(oc::lower(arg).rfind(L"/sub=",0)==0)sub=arg.substr(5);
                else if(oc::fs::equivalent(path(arg),media,ec))same=true;
            }LocalFree(args);}
            if(same && !sub.empty())state.file=oc::fs::absolute(sub);
        }
    }
    if(state.unknown)return {};
    auto file=state.file;
    std::error_code ec;
    if(file.empty()){
        file=media;file.replace_extension(L".srt");
        if(!oc::fs::is_regular_file(file,ec)){
            const auto prefix=oc::lower(media.stem().wstring())+L".";
            path found;
            for(oc::fs::directory_iterator it(media.parent_path(),ec),end;!ec && it!=end;it.increment(ec)){
                const auto& candidate=it->path();
                if(oc::lower(candidate.extension().wstring())!=L".srt" ||
                   oc::lower(candidate.stem().wstring()).rfind(prefix,0)!=0 || !it->is_regular_file(ec))continue;
                if(!found.empty())return {};
                found=candidate;
            }
            if(ec || found.empty())return {};
            file=found;
        }
    }
    return oc::lower(file.extension().wstring())==L".srt" && oc::fs::is_regular_file(file,ec)?file:path{};
}
// Observe an Open dialog that the user invoked. Do not open a dialog to find the subtitle.
struct OpenResult {path file;bool cancelled=false;};
inline thread_local OpenResult* openedSubtitle=nullptr;
inline LRESULT CALLBACK openNotification(int code,WPARAM wp,LPARAM lp){
    if(code>=0 && openedSubtitle){
        auto& msg=*reinterpret_cast<CWPSTRUCT*>(lp);
        if(msg.message==WM_COMMAND && LOWORD(msg.wParam)==IDCANCEL)openedSubtitle->cancelled=true;
        if((msg.message==WM_COMMAND && LOWORD(msg.wParam)==IDOK) ||
           (msg.message==WM_NOTIFY && msg.lParam && reinterpret_cast<NMHDR*>(msg.lParam)->code==CDN_FILEOK)){
            Fields fields;EnumChildWindows(GetAncestor(msg.hwnd,GA_ROOT),readField,reinterpret_cast<LPARAM>(&fields));
            if(!fields.name.empty()){
                path p(fields.name);
                if(!p.is_absolute() && !fields.folder.empty())p=path(fields.folder)/p;
                std::error_code ec;if(p.is_absolute() && oc::fs::is_regular_file(p,ec))openedSubtitle->file=p;
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
inline void queue(HWND player,PlayerState& state){
    if(!state.queued && !state.busy && !active){
        state.queued=!!PostMessageW(player,refreshMessage(),1,0);
    }
}
inline void restore(HWND player,PlayerState& state){
    std::error_code ec;
    if((!oc::fs::is_directory(directory(),ec) && !oc::fs::is_directory(legacyDirectory(),ec)) || !IsWindowEnabled(player))return;
    auto source=sourceFile(player,state);
    std::string key=source.empty()?std::string():identity(source);
    auto saved=key.empty()?oc::Json():oc::json(record(key));
    if(!key.empty() && !saved.contains("offset_ms")){
        auto old=legacyDirectory()/(oc::wide(key)+L".json");
        saved=oc::json(old);
        if(saved.contains("offset_ms"))remember(key,saved.at("offset_ms").get<int>());
    }
    if(saved.contains("offset_ms")){
        int ms=saved.at("offset_ms").get<int>();
        if(!setDelay(player,ms))return;
        state.managed=true;
    }else if(state.managed && !state.unknown){
        SendMessageW(player,WM_COMMAND,10142,0);state.managed=false;
    }
}
inline LRESULT CALLBACK playerProc(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
    auto holder=reinterpret_cast<StatePtr*>(data);
    StatePtr keep=*holder;auto& state=*keep;
    if(active && m==WM_COMMAND && !lp){
        if(active->issuing)active->issuing=false;
        else if(LOWORD(wp)==10865)return 0;
    }
    if(m==refreshMessage()){
        state.queued=false;
        if(state.busy || active)return 0;
        state.busy=true;
        try{restore(h,state);}catch(...){}
        state.busy=false;return 0;
    }
    if(m==WM_NCDESTROY){
        RemoveWindowSubclass(h,playerProc,id);RemovePropW(h,stateKey);delete holder;
        return DefSubclassProc(h,m,wp,lp);
    }
    const auto command=LOWORD(wp);
    bool sourceChanged=m==WM_DROPFILES || (m==WM_COMMAND && !lp &&
        (command==10146 || command==10147 || command==10940 || (command>=29000 && command<=29199)));
    OpenResult selection;auto& opened=selection.file;HHOOK hook=nullptr;
    if(m==WM_DROPFILES){wchar_t file[32768];if(DragQueryFileW((HDROP)wp,0,file,32768))opened=file;}
    const bool choose=m==WM_COMMAND && (command==10146 || command==10147 || command==10940);
    if(choose && !openedSubtitle){
        openedSubtitle=&selection;
        hook=SetWindowsHookExW(WH_CALLWNDPROC,openNotification,nullptr,GetCurrentThreadId());
    }
    auto result=DefSubclassProc(h,m,wp,lp);
    if(openedSubtitle==&selection){if(hook)UnhookWindowsHookEx(hook);openedSubtitle=nullptr;}
    if(sourceChanged && !(choose && selection.cancelled && opened.empty()) && IsWindow(h)){
        sourceFile(h,state);
        auto ext=oc::lower(opened.extension().wstring());
        if(ext==L".srt"){state.file=opened;state.unknown=false;}
        else if(m==WM_COMMAND || ext==L".ass" || ext==L".ssa" || ext==L".sub")state.unknown=true;
        queue(h,state);
    }
    return result;
}
inline void attach(HWND player){
    if(!GetPropW(player,stateKey)){
        StatePtr* state=nullptr;
        try{state=new StatePtr(std::make_shared<PlayerState>());}catch(const std::bad_alloc&){return;}
        if(!SetPropW(player,stateKey,state) || !SetWindowSubclass(player,playerProc,771,reinterpret_cast<DWORD_PTR>(state))){
            RemovePropW(player,stateKey);delete state;return;
        }
    }
}
inline std::wstring saveManual(HWND player){
    auto state=stateOf(player);auto file=state?sourceFile(player,*state):path{};
    if(file.empty())throw std::runtime_error("请将当前外挂 SRT 拖入播放器再记住偏移");
    Query delay{player,nullptr,Action::readDelay,0};
    auto key=identity(file);
    if(!query(delay))throw std::runtime_error("无法读取播放器的字幕偏移");
    remember(key,delay.ms);
    if(auto state=stateOf(player))state->managed=true;
    return L"已记住偏移："+describe(delay.ms);
}
}

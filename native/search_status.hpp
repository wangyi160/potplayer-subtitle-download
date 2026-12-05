#pragma once
#include "search_intent.hpp"

namespace search_status {
constexpr int labelId = 46301;
constexpr UINT_PTR subclass = 0x4F435353;
constexpr wchar_t ticketKey[] = L"SubtitleDownload.CatSearch.Ticket";
constexpr wchar_t reportKey[] = L"SubtitleDownload.CatSearch.Report";
inline UINT changed() { static UINT m = RegisterWindowMessageW(L"SubtitleDownload.CatSearch.Changed"); return m; }
inline UINT attachMessage() { static UINT m = RegisterWindowMessageW(L"SubtitleDownload.CatSearch.Attach"); return m; }

inline void clear(HWND h) {
    RemovePropW(h,search_intent::pending);
    RemovePropW(h,ticketKey);
    RemovePropW(h,reportKey);
}
inline std::wstring failure(unsigned reason) {
    if (reason == 0) return L"无法连接字幕搜索服务，请检查服务地址和网络";
    if (reason == 1) return L"字幕搜索服务返回了无法识别的数据";
    if (reason == 502) return L"搜索服务未能读取上游字幕源，请稍后重试";
    return L"字幕搜索服务返回 HTTP " + std::to_wstring(reason) + L"，请稍后重试";
}

struct View {
    HWND label, list;
    bool searching=false, finished=false, listUpdated=false, renderQueued=false;
    UINT_PTR since=0;
    oc::Handle result;
};

inline int serviceRows(HWND list){
    int rows=0;
    for(int i=0,n=ListView_GetItemCount(list);i<n;++i){
        wchar_t source[128]{};
        ListView_GetItemText(list,i,1,source,128);
        if(wcscmp(source,L"字幕搜索服务")==0)++rows;
    }
    return rows;
}

inline void render(HWND h, View& v) {
    UINT_PTR report = reinterpret_cast<UINT_PTR>(GetPropW(h,reportKey));
    unsigned phase = report & 255, n = (report >> 8) & 65535, detail = (report >> 24) & 65535;
    std::wstring s = L"字幕搜索服务：";
    switch (phase) {
    case 1: s += L"正在连接，搜索匹配字幕…"; break;
    case 2: s += L"正在读取字幕版本 " + std::to_wstring(n) + L" / " + std::to_wstring(detail) + L"…"; break;
    case 3: case 7: {
        int rows=v.listUpdated?serviceRows(v.list):0;
        if(!rows || (v.searching && static_cast<unsigned>(rows)<n)){
            s=L"正在更新字幕列表…";
        }else{
            s+=L"找到 "+std::to_wstring(rows)+L" 条可下载字幕";
            if(phase==7)s+=L"，另有 "+std::to_wstring(detail)+L" 个版本读取失败";
        }
        break;
    }
    case 4: s += L"没有找到匹配的字幕"; break;
    case 5: s += L"找到了匹配的版本，尚无可下载字幕"; break;
    case 6: s += failure(detail); break;
    case 8: s = L"请输入片名或编号再搜索"; break;
    case 9: s = L"无法创建本次搜索的临时文件"; break;
    default:
        if (v.searching) s = L"正在搜索在线字幕，等待字幕源响应…";
        else if (v.finished) {
            int rows = ListView_GetItemCount(v.list);
            s = rows ? L"搜索结束，列表中有 " + std::to_wstring(rows) + L" 条字幕" : L"列表为空，字幕源未提供具体原因";
        } else s = L"确认片名或编号后，点击「按标题搜索」";
    }
    if ((phase == 1 || phase == 2) && v.finished) s = L"字幕搜索服务：搜索结束前未收到完整响应，请重试";
    wchar_t current[256]{};
    GetWindowTextW(v.label,current,256);
    if (s != current) SetWindowTextW(v.label,s.c_str());
}

inline RECT bounds(HWND h, HWND parent) {
    RECT r{};
    GetWindowRect(h,&r);
    MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&r),2);
    return r;
}

inline void layout(HWND h, View& v) {
    auto list = bounds(v.list,h), button = bounds(GetDlgItem(h,3033),h);
    int pad = MulDiv(4,GetDpiForWindow(h),96);
    int height = std::max<int>(button.bottom-button.top,MulDiv(20,GetDpiForWindow(h),96));
    int y = button.bottom + pad;
    SetWindowPos(v.label,HWND_TOP,list.left,y,list.right-list.left,height,SWP_NOACTIVATE);
    int top = y + height + pad;
    if (list.top < top && list.bottom > top)
        SetWindowPos(v.list,nullptr,list.left,top,list.right-list.left,list.bottom-top,SWP_NOZORDER|SWP_NOACTIVATE);
}

inline bool busyTitle(HWND h) {
    wchar_t title[256]{};
    GetWindowTextW(h,title,256);
    return wcsstr(title,L"...") || wcsstr(title,L"…");
}

// On open PotPlayer adds a search status after the dialog's localized title.
// The provider has not searched yet, so show the original dialog caption.
inline std::wstring idleTitle(const wchar_t* caption) {
    std::wstring title=caption ? caption : L"";
    auto separator=title.find(L" - ");
    if(separator!=std::wstring::npos)title.resize(separator);
    return title;
}

inline LRESULT CALLBACK dialogProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto& v = *reinterpret_cast<View*>(data);
    if(msg==WM_SETTEXT && !v.since && lp){
        auto title=idleTitle(reinterpret_cast<const wchar_t*>(lp));
        return DefSubclassProc(h,msg,wp,reinterpret_cast<LPARAM>(title.c_str()));
    }
    if (msg == WM_NCDESTROY) {
        clear(h);
        RemoveWindowSubclass(h,dialogProc,id);
        delete &v;
        return DefSubclassProc(h,msg,wp,lp);
    }
    if (msg == changed()) {
        if(!wp)v.renderQueued=false;
        if (wp) {
            if (wp != v.since) return 0;
            if ((lp & 255) == 1) {
                if(reinterpret_cast<WPARAM>(GetPropW(h,ticketKey))==wp)return 0;
                SetPropW(h,ticketKey,reinterpret_cast<HANDLE>(wp));
            }
            if (reinterpret_cast<WPARAM>(GetPropW(h,ticketKey)) != wp) return 0;
            SetPropW(h,reportKey,reinterpret_cast<HANDLE>(lp));
        }
        render(h,v);
        return 0;
    }
    if (msg == WM_COMMAND && HIWORD(wp) == BN_CLICKED && (LOWORD(wp)==3033 || LOWORD(wp)==3030)) {
        clear(h);
        if(v.result.h && v.result.h!=INVALID_HANDLE_VALUE)CloseHandle(v.result.h);
        v.result.h=nullptr;
        LARGE_INTEGER stamp;
        QueryPerformanceCounter(&stamp);
        auto query=oc::text(GetDlgItem(h,3069));
        SetDlgItemTextW(h,search_intent::queryId,query.c_str());
        v.searching = LOWORD(wp)==3030 || query.find_first_not_of(L" \t\r\n") != std::wstring::npos;
        v.since = v.searching ? static_cast<UINT_PTR>(stamp.QuadPart) : 0;
        if(v.searching){
            v.result.h=search_intent::openResult(GetCurrentProcessId(),v.since,true);
            if(v.result.h==INVALID_HANDLE_VALUE){SetPropW(h,reportKey,reinterpret_cast<HANDLE>(9));render(h,v);return 0;}
            SetPropW(h,search_intent::pending,reinterpret_cast<HANDLE>(v.since));
        }
        v.listUpdated = false;
        v.finished = false;
        render(h,v);
    }
    if(msg==WM_NOTIFY && lp && v.since){
        auto notification=reinterpret_cast<NMHDR*>(lp);
        if(notification->hwndFrom==v.list && (notification->code==LVN_INSERTITEM ||
            notification->code==LVN_DELETEALLITEMS || notification->code==LVN_DELETEITEM ||
            notification->code==LVN_ITEMCHANGED)){
            v.listUpdated=true;
            if(!v.renderQueued){v.renderQueued=true;PostMessageW(h,changed(),0,0);}
        }
    }
    LRESULT result = DefSubclassProc(h,msg,wp,lp);
    if (msg == WM_SIZE || msg == WM_DPICHANGED) layout(h,v);
    if (msg == WM_SETTEXT && v.since) {
        bool busy = busyTitle(h);
        v.finished = !busy && (v.finished || v.searching || ListView_GetItemCount(v.list)>0);
        v.searching = busy;
        PostMessageW(h,changed(),0,0);
    }
    return result;
}

inline void attach(HWND h) {
    if (GetDlgItem(h,labelId)) return;
    HWND list = GetDlgItem(h,3242);
    if (!list || !GetDlgItem(h,3033)) return;
    HWND label = CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_CENTERIMAGE|SS_ENDELLIPSIS|SS_NOPREFIX,
        0,0,0,0,h,reinterpret_cast<HMENU>(labelId),GetModuleHandleW(nullptr),nullptr);
    if (!label) return;
    // The provider runs on a separate thread and may receive the original filename
    // even for title searches. Publish the exact text submitted by this click.
    HWND query=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,0,0,h,
        reinterpret_cast<HMENU>(search_intent::queryId),GetModuleHandleW(nullptr),nullptr);
    if(!query){DestroyWindow(label);return;}
    auto* v = new(std::nothrow) View{label,list};
    if (!v || !SetWindowSubclass(h,dialogProc,subclass,reinterpret_cast<DWORD_PTR>(v))) {
        delete v;
        DestroyWindow(query);
        DestroyWindow(label);
        return;
    }
    SendMessageW(label,WM_SETFONT,SendMessageW(GetDlgItem(h,3033),WM_GETFONT,0,0),TRUE);
    wchar_t caption[512]{};
    GetWindowTextW(h,caption,512);
    auto title=idleTitle(caption);
    if(title!=caption)SetWindowTextW(h,title.c_str());
    layout(h,*v);
    render(h,*v);
}
}

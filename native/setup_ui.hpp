#pragma once

struct UI {
    HWND window=nullptr,heading=nullptr,combo=nullptr,status=nullptr,button=nullptr,browse=nullptr;
    HFONT font=nullptr,titleFont=nullptr,smallFont=nullptr;
    HBRUSH background=nullptr,field=nullptr;
    std::vector<fs::path> players;
    fs::path remove,installed,root;
    std::thread worker;
    int dpi=96;
    bool busy=false,removed=false,error=false,registration=true;
    int px(int value)const{return MulDiv(value,dpi,96);}
};

static void setup_status(UI& ui,const std::wstring& value,bool error=false){
    ui.error=error;
    SetWindowTextW(ui.status,value.c_str());
    InvalidateRect(ui.status,nullptr,TRUE);
}

static void setup_selection(UI& ui,const fs::path& player){
    SetWindowTextW(ui.combo,player.c_str());
    if(player.empty()){
        setup_status(ui,L"未检测到 PotPlayer，点击“选择…”指定播放器。",true);
        SetWindowTextW(ui.button,L"请选择播放器");EnableWindow(ui.button,FALSE);return;
    }
    try{validate(player);}catch(const std::exception& e){
        setup_status(ui,wide(e.what()),true);SetWindowTextW(ui.button,L"请选择播放器");EnableWindow(ui.button,FALSE);return;
    }
    auto version=setup_player::version(player);
    if(ui.remove.empty() && !version.known){
        setup_status(ui,L"无法读取 PotPlayer 版本，请重新选择或更新播放器。",true);
        SetWindowTextW(ui.button,L"无法确认版本");EnableWindow(ui.button,FALSE);return;
    }
    auto detected=L"已检测：PotPlayer "+version.display()+L"  ·  64 位";
    if(ui.remove.empty() && !version.meets_minimum()){
        setup_status(ui,detected+L"\n版本低于 1.7，请先升级播放器。",true);
        SetWindowTextW(ui.button,L"请先升级 PotPlayer");EnableWindow(ui.button,FALSE);return;
    }
    setup_status(ui,detected);
    auto root=ui.root.empty()?install_root(player):ui.root;
    bool installed=!player.empty() && json(root/L"installation.json").value("state",std::string())=="installed";
    SetWindowTextW(ui.button,ui.remove.empty()?(installed?L"更新":L"安装"):L"卸载");
    EnableWindow(ui.button,!player.empty());
}

static void round_box(HDC dc,RECT r,COLORREF fill,COLORREF border,int radius){
    auto brush=CreateSolidBrush(fill);auto pen=CreatePen(PS_SOLID,1,border);
    auto previousBrush=SelectObject(dc,brush),previousPen=SelectObject(dc,pen);
    RoundRect(dc,r.left,r.top,r.right,r.bottom,radius,radius);
    SelectObject(dc,previousBrush);SelectObject(dc,previousPen);DeleteObject(brush);DeleteObject(pen);
}

static LRESULT CALLBACK setup_button(HWND h,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
    if(message==WM_MOUSEMOVE){
        TRACKMOUSEEVENT track{sizeof track,TME_LEAVE,h,0};TrackMouseEvent(&track);InvalidateRect(h,nullptr,FALSE);
    }else if(message==WM_MOUSELEAVE || message==WM_ENABLE)InvalidateRect(h,nullptr,FALSE);
    else if(message==WM_NCDESTROY)RemoveWindowSubclass(h,setup_button,id);
    return DefSubclassProc(h,message,wp,lp);
}

static LRESULT CALLBACK window_proc(HWND h,UINT message,WPARAM wp,LPARAM lp){
    auto p=reinterpret_cast<UI*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(message==WM_NCCREATE){
        p=static_cast<UI*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));p->window=h;
    }
    if(!p)return DefWindowProcW(h,message,wp,lp);
    if(message==WM_PAINT){
        PAINTSTRUCT paint;auto dc=BeginPaint(h,&paint);
        RECT icon{p->px(28),p->px(28),p->px(72),p->px(72)};
        round_box(dc,icon,RGB(251,215,72),RGB(251,215,72),p->px(12));
        auto pen=CreatePen(PS_SOLID,p->px(2),RGB(31,34,39));auto previous=SelectObject(dc,pen);
        auto brush=SelectObject(dc,GetStockObject(NULL_BRUSH));
        RoundRect(dc,p->px(38),p->px(39),p->px(62),p->px(60),p->px(3),p->px(3));
        for(int y:{47,53}){MoveToEx(dc,p->px(43),p->px(y),nullptr);LineTo(dc,p->px(57),p->px(y));}
        SelectObject(dc,brush);SelectObject(dc,previous);DeleteObject(pen);
        if(p->combo){RECT field{p->px(28),p->px(132),p->px(436),p->px(176)};
            round_box(dc,field,RGB(246,247,249),RGB(225,228,232),p->px(8));}
        EndPaint(h,&paint);return 0;
    }
    if(message==WM_CTLCOLORSTATIC || message==WM_CTLCOLOREDIT){
        HDC dc=reinterpret_cast<HDC>(wp);HWND control=reinterpret_cast<HWND>(lp);
        if(control==p->combo){SetTextColor(dc,RGB(37,42,49));SetBkColor(dc,RGB(246,247,249));return reinterpret_cast<LRESULT>(p->field);}
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,control==p->heading?RGB(29,33,39):(control==p->status&&p->error?RGB(181,44,43):RGB(104,112,123)));
        return reinterpret_cast<LRESULT>(p->background);
    }
    if(message==WM_DRAWITEM){
        auto d=reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if(d->CtlID==101 || d->CtlID==102){
            bool primary=d->CtlID==102,disabled=d->itemState&ODS_DISABLED,pressed=d->itemState&ODS_SELECTED;
            POINT cursor{};GetCursorPos(&cursor);ScreenToClient(d->hwndItem,&cursor);bool hover=PtInRect(&d->rcItem,cursor);
            COLORREF fill=primary?RGB(251,215,72):RGB(255,255,255);
            if(disabled)fill=RGB(238,240,243);
            else if(pressed)fill=primary?RGB(232,191,37):RGB(233,236,240);
            else if(hover)fill=primary?RGB(255,223,97):RGB(246,247,249);
            FillRect(d->hDC,&d->rcItem,p->background);
            round_box(d->hDC,d->rcItem,fill,primary?fill:RGB(215,220,226),p->px(8));
            SetBkMode(d->hDC,TRANSPARENT);SetTextColor(d->hDC,disabled?RGB(151,157,165):RGB(31,35,41));
            auto previous=SelectObject(d->hDC,p->font);auto label=text(d->hwndItem);RECT r=d->rcItem;
            DrawTextW(d->hDC,label.c_str(),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            SelectObject(d->hDC,previous);
            if(d->itemState&ODS_FOCUS){InflateRect(&r,-p->px(4),-p->px(4));DrawFocusRect(d->hDC,&r);}
            return TRUE;
        }
    }
    if(message==WM_COMMAND){
        if(LOWORD(wp)==101 && !p->busy && p->installed.empty() && !p->removed){
            wchar_t file[32768]{};OPENFILENAMEW pick{sizeof pick};pick.hwndOwner=h;
            pick.lpstrFilter=L"PotPlayer 64 位\0PotPlayerMini64.exe\0\0";pick.lpstrFile=file;pick.nMaxFile=32768;
            pick.lpstrTitle=L"选择 PotPlayer";pick.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
            if(GetOpenFileNameW(&pick))try{setup_selection(*p,fs::path(file).parent_path());}
                catch(const std::exception& e){setup_status(*p,wide(e.what()),true);}
            return 0;
        }
        if(LOWORD(wp)==102 && !p->busy && IsWindowEnabled(p->button)){
            if(p->removed){DestroyWindow(h);return 0;}
            if(!p->installed.empty()){
                auto result=ShellExecuteW(h,L"open",(p->installed/L"PotPlayerMini64.exe").c_str(),nullptr,p->installed.c_str(),SW_SHOWNORMAL);
                if(reinterpret_cast<INT_PTR>(result)<=32){setup_status(*p,L"无法打开 PotPlayer，请从原快捷方式启动。",true);return 0;}
                DestroyWindow(h);return 0;
            }
            fs::path player=text(p->combo);p->busy=true;
            for(HWND control:{p->button,p->browse,p->combo})EnableWindow(control,FALSE);
            SetWindowTextW(p->button,p->remove.empty()?L"正在安装…":L"正在卸载…");setup_status(*p,L"");
            p->worker=std::thread([p,player]{
                try{
                    auto progress=[p](std::wstring s){PostMessageW(p->window,WM_APP+1,0,reinterpret_cast<LPARAM>(new std::wstring(s)));};
                    Json record=p->remove.empty()?install(player,p->root,p->registration,progress):uninstall(p->remove,p->registration);
                    PostMessageW(p->window,WM_APP+2,1,reinterpret_cast<LPARAM>(new std::wstring(wide(record.at("player")))));
                }catch(const std::exception& e){PostMessageW(p->window,WM_APP+2,0,reinterpret_cast<LPARAM>(new std::wstring(wide(e.what()))));}
            });
            return 0;
        }
    }
    if(message==WM_APP+1){std::unique_ptr<std::wstring> s(reinterpret_cast<std::wstring*>(lp));setup_status(*p,*s);return 0;}
    if(message==WM_APP+2){
        if(p->worker.joinable())p->worker.join();p->busy=false;
        std::unique_ptr<std::wstring> s(reinterpret_cast<std::wstring*>(lp));EnableWindow(p->button,TRUE);
        if(wp){
            p->removed=!p->remove.empty();if(!p->removed)p->installed=*s;
            SetWindowTextW(p->heading,p->removed?L"卸载完成":L"安装完成");
            SetWindowTextW(p->button,p->removed?L"完成":L"打开 PotPlayer");setup_status(*p,L"");
        }else{
            EnableWindow(p->browse,TRUE);EnableWindow(p->combo,TRUE);
            setup_selection(*p,fs::path(text(p->combo)));
            if(IsWindowEnabled(p->button))SetWindowTextW(p->button,p->remove.empty()?L"重试安装":L"重试卸载");
            setup_status(*p,*s,true);
        }
        return 0;
    }
    if(message==WM_CLOSE){if(!p->busy)DestroyWindow(h);return 0;}
    if(message==WM_DESTROY){PostQuitMessage(0);return 0;}
    return DefWindowProcW(h,message,wp,lp);
}

static int setup_ui(HINSTANCE instance,const fs::path& remove,const fs::path& selected,const fs::path& root,bool registration){
    SetProcessDPIAware();INITCOMMONCONTROLSEX common{sizeof common,ICC_STANDARD_CLASSES};InitCommonControlsEx(&common);
    UI ui;ui.players=detect();ui.remove=remove;ui.root=root;ui.registration=registration;
    HDC screen=GetDC(nullptr);ui.dpi=GetDeviceCaps(screen,LOGPIXELSX);ReleaseDC(nullptr,screen);
    ui.background=CreateSolidBrush(RGB(255,255,255));ui.field=CreateSolidBrush(RGB(246,247,249));
    auto font=[&](int size,int weight){return CreateFontW(-ui.px(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");};
    ui.font=font(14,FW_NORMAL);ui.titleFont=font(22,FW_SEMIBOLD);ui.smallFont=font(13,FW_NORMAL);
    WNDCLASSW wc{};wc.lpfnWndProc=window_proc;wc.hInstance=instance;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hbrBackground=ui.background;wc.lpszClassName=L"PotPlayerSubtitleDownloadSetup";RegisterClassW(&wc);
    DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    RECT size{0,0,ui.px(560),ui.px(334)};AdjustWindowRectEx(&size,style,FALSE,0);
    POINT cursor{};GetCursorPos(&cursor);MONITORINFO monitor{sizeof monitor};GetMonitorInfoW(MonitorFromPoint(cursor,MONITOR_DEFAULTTOPRIMARY),&monitor);
    int width=size.right-size.left,height=size.bottom-size.top;
    auto h=CreateWindowExW(0,wc.lpszClassName,remove.empty()?L"PotPlayer 插件安装":L"PotPlayer 插件卸载",style,
        monitor.rcWork.left+(monitor.rcWork.right-monitor.rcWork.left-width)/2,
        monitor.rcWork.top+(monitor.rcWork.bottom-monitor.rcWork.top-height)/2,width,height,nullptr,nullptr,instance,&ui);
    if(!h)throw std::runtime_error("无法打开安装界面");
    auto control=[&](const wchar_t* cls,const wchar_t* label,DWORD flags,int x,int y,int w,int ht,int id,HFONT font){
        auto c=CreateWindowExW(0,cls,label,WS_CHILD|WS_VISIBLE|flags,ui.px(x),ui.px(y),ui.px(w),ui.px(ht),h,reinterpret_cast<HMENU>(INT_PTR(id)),instance,nullptr);
        SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);return c;
    };
    ui.heading=control(L"STATIC",remove.empty()?L"字幕下载与微调":L"卸载字幕插件",SS_LEFT,88,34,444,36,110,ui.titleFont);
    control(L"STATIC",L"播放器位置",SS_LEFT,28,106,300,22,111,ui.smallFont);
    ui.combo=control(L"EDIT",L"",ES_AUTOHSCROLL|ES_READONLY|WS_TABSTOP,40,144,384,24,100,ui.font);
    ui.browse=control(L"BUTTON",L"选择…",BS_OWNERDRAW|WS_TABSTOP,448,132,84,44,101,ui.font);
    ui.status=control(L"STATIC",L"",SS_LEFT|SS_NOPREFIX,28,188,504,62,103,ui.smallFont);
    ui.button=control(L"BUTTON",L"安装",BS_OWNERDRAW|WS_TABSTOP,28,262,504,44,102,ui.font);
    for(auto button:{ui.button,ui.browse})SetWindowSubclass(button,setup_button,1,0);
    fs::path player=selected;
    if(!remove.empty())player=path(json(remove/L"installation.json").at("player"));
    else if(player.empty()&&!ui.players.empty())player=ui.players[0];
    setup_selection(ui,player);if(!remove.empty())ShowWindow(ui.browse,SW_HIDE);
    ShowWindow(h,SW_SHOWNORMAL);UpdateWindow(h);SetFocus(IsWindowEnabled(ui.button)?ui.button:ui.browse);
    MSG message;
    while(GetMessageW(&message,nullptr,0,0)>0){
        if(message.message==WM_KEYDOWN&&message.wParam==VK_RETURN){
            HWND target=GetFocus()==ui.browse?ui.browse:ui.button;
            if(IsWindowEnabled(target))SendMessageW(h,WM_COMMAND,GetDlgCtrlID(target),reinterpret_cast<LPARAM>(target));
        }else if(!IsDialogMessageW(h,&message)){TranslateMessage(&message);DispatchMessageW(&message);}
    }
    for(HFONT f:{ui.font,ui.titleFont,ui.smallFont})DeleteObject(f);DeleteObject(ui.background);DeleteObject(ui.field);
    return 0;
}

#pragma once
#include "core.hpp"

namespace download_bridge {
inline oc::fs::path directory(){
    HMODULE module=nullptr;wchar_t path[32768];
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&directory),&module))throw std::runtime_error("Download module missing");
    DWORD n=GetModuleFileNameW(module,path,32768);
    if(!n || n>=32768)throw std::runtime_error("Download module path invalid");
    return oc::fs::path(std::wstring(path,n)).parent_path();
}
inline std::string fetch(const std::wstring& id,HWND dialog){
    SECURITY_ATTRIBUTES security{sizeof security,nullptr,TRUE};
    oc::Handle input,output,done(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    if(!done.h || !CreatePipe(&input.h,&output.h,&security,0) ||
       !SetHandleInformation(input,HANDLE_FLAG_INHERIT,0))throw std::runtime_error("Download pipe failed");
    oc::Handle nullInput(CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,0,nullptr));
    if(nullInput.h==INVALID_HANDLE_VALUE)throw std::runtime_error("Download input failed");
    SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
    std::vector<BYTE> attributes(bytes);
    STARTUPINFOEXW startup{};startup.StartupInfo.cb=sizeof startup;
    startup.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if(!InitializeProcThreadAttributeList(startup.lpAttributeList,1,0,&bytes))throw std::runtime_error("Download startup failed");
    HANDLE inherited[]={output.h,nullInput.h};
    bool configured=!!UpdateProcThreadAttribute(startup.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherited,sizeof inherited,nullptr,nullptr);
    startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput=nullInput;startup.StartupInfo.hStdOutput=output;startup.StartupInfo.hStdError=output;
    auto exe=directory()/L"subtitle-tools.exe";
    auto command=oc::command({exe.wstring(),L"service-download",id});
    PROCESS_INFORMATION process{};
    bool created=configured && CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,TRUE,
        CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,exe.parent_path().c_str(),&startup.StartupInfo,&process);
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    if(!created)throw std::runtime_error("Download helper failed");
    oc::Handle child(process.hProcess),thread(process.hThread);
    CloseHandle(output.h);output.h=nullptr;
    std::string response;
    std::thread reader;
    try{reader=std::thread([&]{
        try{
            char buffer[16384];DWORD n;
            while(ReadFile(input,buffer,sizeof buffer,&n,nullptr) && n){
                if(response.size()+n>48*1024*1024)throw std::runtime_error("Download response too large");
                response.append(buffer,n);
            }
        }catch(...){response.clear();TerminateProcess(child,1);}
        SetEvent(done);
    });}catch(...){TerminateProcess(child,1);throw;}
    // An event wakes the UI when output is complete. No polling timer is installed.
    ULONGLONG deadline=GetTickCount64()+65000;
    bool timedOut=false,quit=false;int exitCode=0;
    while(WaitForSingleObject(done,0)!=WAIT_OBJECT_0){
        auto now=GetTickCount64();
        if(now>=deadline){timedOut=true;TerminateProcess(child,1);break;}
        DWORD wait=MsgWaitForMultipleObjectsEx(1,&done.h,static_cast<DWORD>(deadline-now),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(wait==WAIT_OBJECT_0)break;
        if(wait==WAIT_TIMEOUT || wait==WAIT_FAILED){timedOut=true;TerminateProcess(child,1);break;}
        MSG message;
        for(int n=0;n<100 && PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++n){
            if(message.message==WM_QUIT){quit=true;exitCode=static_cast<int>(message.wParam);TerminateProcess(child,1);break;}
            if(!dialog || !IsDialogMessageW(dialog,&message)){TranslateMessage(&message);DispatchMessageW(&message);}
        }
        if(quit)break;
    }
    reader.join();
    if(quit)PostQuitMessage(exitCode);
    return timedOut?R"({"code":408,"body":""})":response;
}
}

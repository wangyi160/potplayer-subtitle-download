#pragma once
#include "core.hpp"
using namespace oc;
static DWORD pidof(HWND h){DWORD p=0;GetWindowThreadProcessId(h,&p);return p;}
static std::wstring cls(HWND h){wchar_t b[128]={};GetClassNameW(h,b,128);return b;}
static std::vector<HWND> windows(HWND parent=nullptr){std::vector<HWND> v;auto f=[](HWND h,LPARAM p)->BOOL{((std::vector<HWND>*)p)->push_back(h);return TRUE;};if(parent)EnumChildWindows(parent,f,(LPARAM)&v);else EnumWindows(f,(LPARAM)&v);return v;}
static void start_hidden(std::vector<std::wstring> args){STARTUPINFOW si={sizeof si};PROCESS_INFORMATION pi={};auto cmd=command(args);if(!CreateProcessW(args[0].c_str(),cmd.data(),0,0,FALSE,CREATE_NO_WINDOW,0,self().parent_path().c_str(),&si,&pi))throw std::runtime_error("无法启动原生助手");CloseHandle(pi.hProcess);CloseHandle(pi.hThread);}
static fs::path media_path(DWORD pid,const std::wstring& title){
 // Query handles owned by this player only; never infer a path from a title.
 struct Entry{HANDLE handle;ULONG_PTR handles,pointers;ULONG access,type,attributes,reserved;};struct Snapshot{ULONG_PTR count,reserved;Entry entries[1];};
 using Query=LONG(NTAPI*)(HANDLE,ULONG,PVOID,ULONG,PULONG);auto query=(Query)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationProcess");Handle process(OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_DUP_HANDLE,FALSE,pid));if(!process.h)return {};ULONG needed=0;std::vector<BYTE> data(65536);LONG status=query(process,51,data.data(),(ULONG)data.size(),&needed);if(status<0&&needed>data.size()&&needed<16*1024*1024){data.resize(needed+1024);status=query(process,51,data.data(),(ULONG)data.size(),&needed);}if(status<0)return {};auto snap=(Snapshot*)data.data();if(snap->count>(data.size()-16)/sizeof(Entry))return {};std::set<fs::path> candidates;std::set<std::wstring> extensions={L".wav",L".mp3",L".flac",L".m4a",L".aac",L".ogg",L".opus",L".wma",L".mp4",L".mkv",L".avi",L".mov",L".ts",L".m2ts",L".webm",L".wmv",L".mpeg",L".mpg"};
 for(size_t i=0;i<snap->count;++i){HANDLE d=0;if(!DuplicateHandle(process,snap->entries[i].handle,GetCurrentProcess(),&d,0,FALSE,DUPLICATE_SAME_ACCESS))continue;Handle copy(d);if(GetFileType(copy)!=FILE_TYPE_DISK)continue;wchar_t b[32768];DWORD n=GetFinalPathNameByHandleW(copy,b,32768,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);if(!n||n>=32768)continue;std::wstring name(b,n);if(name.rfind(L"\\\\?\\",0)==0)name.erase(0,4);fs::path p(name);if(extensions.count(lower(p.extension().wstring())))candidates.insert(p);}
 if(candidates.size()==1)return *candidates.begin();fs::path chosen;for(auto& p:candidates)if(lower(title).find(lower(p.filename().wstring()))!=std::wstring::npos){if(!chosen.empty())return {};chosen=p;}return chosen;
}
static void stdout_text(const std::string& value){DWORD written;WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),value.data(),(DWORD)value.size(),&written,0);}

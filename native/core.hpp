#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <thread>
#include <atomic>
#include <mutex>
#include <functional>
#include <algorithm>
#include <stdexcept>
#include "../third_party/json.hpp"
namespace oc {
namespace fs=std::filesystem;using Json=nlohmann::json;
inline std::wstring wide(const std::string& s){if(s.empty())return {};int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),0,0);if(!n)throw std::runtime_error("无效 UTF-8");std::wstring r(n,0);MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),r.data(),n);return r;}
inline std::string utf8(const std::wstring& s){if(s.empty())return {};int n=WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),0,0,0,0);std::string r(n,0);WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),r.data(),n,0,0);return r;}
inline std::string str(const fs::path& p){return utf8(p.wstring());}
inline fs::path path(const std::string& s){return fs::path(wide(s));}
inline fs::path env(const wchar_t* name){wchar_t b[32768];DWORD n=GetEnvironmentVariableW(name,b,32768);if(!n||n>=32768)throw std::runtime_error("用户目录不可用");return fs::path(b);}
inline fs::path self(){wchar_t b[32768];DWORD n=GetModuleFileNameW(0,b,32768);return fs::path(std::wstring(b,n));}
inline std::string read(const fs::path& p){HANDLE h=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,0);if(h==INVALID_HANDLE_VALUE)throw std::runtime_error("无法读取文件："+str(p));std::string out;char buffer[65536];DWORD count;try{for(;;){if(!ReadFile(h,buffer,sizeof buffer,&count,0))throw std::runtime_error("文件读取失败："+str(p));if(!count)break;out.append(buffer,count);}}catch(...){CloseHandle(h);throw;}CloseHandle(h);return out;}
inline void write(const fs::path& p,const std::string& s){fs::create_directories(p.parent_path());auto tmp=p;tmp+=L".writing-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetCurrentThreadId());{std::ofstream f(tmp,std::ios::binary|std::ios::trunc);f.write(s.data(),s.size());f.close();if(!f)throw std::system_error(GetLastError(),std::system_category(),"文件写入失败");}if(!MoveFileExW(tmp.c_str(),p.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){auto error=GetLastError();std::error_code ignored;fs::remove(tmp,ignored);throw std::system_error(error,std::system_category(),"文件替换失败："+str(p));}}
inline Json json(const fs::path& p,Json fallback=Json::object()){if(!fs::exists(p))return fallback;return Json::parse(read(p));}
inline void save(const fs::path& p,const Json& j){write(p,j.dump(2));}
inline std::string hash_data(const std::string& s){BCRYPT_ALG_HANDLE a=0;BCRYPT_HASH_HANDLE h=0;DWORD n=0,cb=0;BCryptOpenAlgorithmProvider(&a,BCRYPT_SHA256_ALGORITHM,0,0);BCryptGetProperty(a,BCRYPT_OBJECT_LENGTH,(PUCHAR)&n,sizeof n,&cb,0);std::vector<BYTE> obj(n),digest(32);BCryptCreateHash(a,&h,obj.data(),n,0,0,0);BCryptHashData(h,(PUCHAR)s.data(),(ULONG)s.size(),0);BCryptFinishHash(h,digest.data(),32,0);BCryptDestroyHash(h);BCryptCloseAlgorithmProvider(a,0);static const char* hex="0123456789abcdef";std::string r;for(BYTE b:digest){r+=hex[b>>4];r+=hex[b&15];}return r;}
inline std::string hash_file(const fs::path& p){BCRYPT_ALG_HANDLE a=0;BCRYPT_HASH_HANDLE h=0;DWORD n=0,cb=0;BCryptOpenAlgorithmProvider(&a,BCRYPT_SHA256_ALGORITHM,0,0);BCryptGetProperty(a,BCRYPT_OBJECT_LENGTH,(PUCHAR)&n,sizeof n,&cb,0);std::vector<BYTE> obj(n),digest(32),buffer(1<<20);BCryptCreateHash(a,&h,obj.data(),n,0,0,0);std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("无法校验文件");while(f){f.read((char*)buffer.data(),buffer.size());if(f.gcount())BCryptHashData(h,buffer.data(),(ULONG)f.gcount(),0);}BCryptFinishHash(h,digest.data(),32,0);BCryptDestroyHash(h);BCryptCloseAlgorithmProvider(a,0);const char* hex="0123456789abcdef";std::string r;for(BYTE b:digest){r+=hex[b>>4];r+=hex[b&15];}return r;}
inline std::wstring quote(const std::wstring& s){std::wstring r=L"\"";size_t slash=0;for(auto c:s){if(c==L'\\'){++slash;continue;}if(c==L'"')r.append(slash*2+1,L'\\');else r.append(slash,L'\\');slash=0;r+=c;}r.append(slash*2,L'\\');return r+L'"';}
inline std::wstring command(const std::vector<std::wstring>& args){std::wstring r;for(auto& a:args){if(!r.empty())r+=L' ';r+=quote(a);}return r;}
struct Handle{HANDLE h=nullptr;Handle()=default;Handle(HANDLE v):h(v){}~Handle(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;operator HANDLE()const{return h;}};
inline fs::path resolved_file(const fs::path& p){Handle file(CreateFileW(p.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,0));if(file.h==INVALID_HANDLE_VALUE)return p;wchar_t b[32768];DWORD n=GetFinalPathNameByHandleW(file,b,32768,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);if(!n||n>=32768)return p;std::wstring value(b,n);if(value.rfind(L"\\\\?\\UNC\\",0)==0)value=L"\\\\"+value.substr(8);else if(value.rfind(L"\\\\?\\",0)==0)value.erase(0,4);return fs::path(value);}
struct NamedLock {Handle handle;bool locked=false;NamedLock(const std::wstring& name,HANDLE cancel=nullptr,DWORD timeout=INFINITE):handle(CreateMutexW(0,FALSE,name.c_str())){if(!handle.h)throw std::runtime_error("无法创建任务锁");HANDLE waits[]={handle.h,cancel};DWORD r=WaitForMultipleObjects(cancel?2:1,waits,FALSE,timeout);locked=r==WAIT_OBJECT_0||r==WAIT_ABANDONED_0;if(!locked)throw std::runtime_error(r==WAIT_TIMEOUT?"此任务已在其他窗口中运行":"已取消");}~NamedLock(){if(locked)ReleaseMutex(handle);}};
inline fs::path process_path(DWORD pid){Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid));wchar_t b[32768];DWORD n=32768;if(!h.h||!QueryFullProcessImageNameW(h,0,b,&n))return {};return fs::path(std::wstring(b,n));}
inline DWORD parent_pid(){Handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));PROCESSENTRY32W p={sizeof p};if(Process32FirstW(snap,&p))do{if(p.th32ProcessID==GetCurrentProcessId())return p.th32ParentProcessID;}while(Process32NextW(snap,&p));return 0;}
inline std::wstring text(HWND h){int n=GetWindowTextLengthW(h);std::wstring r(n+1,0);GetWindowTextW(h,r.data(),n+1);r.resize(n);return r;}
struct WindowBusy:std::runtime_error {WindowBusy():std::runtime_error("播放器暂忙"){} };
inline LRESULT send(HWND h,UINT m,WPARAM w=0,LPARAM l=0){DWORD_PTR r=0;if(!SendMessageTimeoutW(h,m,w,l,SMTO_ABORTIFHUNG|SMTO_BLOCK,200,&r))throw WindowBusy();return (LRESULT)r;}
inline std::wstring combo(HWND h){int i=(int)send(h,CB_GETCURSEL);if(i<0)return {};int n=(int)send(h,CB_GETLBTEXTLEN,i);if(n<0||n>4096)return {};std::wstring r(n+1,0);send(h,CB_GETLBTEXT,i,(LPARAM)r.data());r.resize(n);return r;}
inline std::wstring lower(std::wstring s){std::transform(s.begin(),s.end(),s.begin(),[](wchar_t c){return towlower(c);});return s;}
inline fs::path local(){return env(L"LOCALAPPDATA")/L"PotPlayerSubtitleDownload";}
struct Http {
 HINTERNET session=0,connect=0,request=0;
 ~Http(){if(request)WinHttpCloseHandle(request);if(connect)WinHttpCloseHandle(connect);if(session)WinHttpCloseHandle(session);}
 void open(const std::wstring& url,const wchar_t* method,bool direct=false){URL_COMPONENTS c={sizeof c};c.dwHostNameLength=c.dwUrlPathLength=c.dwExtraInfoLength=(DWORD)-1;if(!WinHttpCrackUrl(url.c_str(),0,0,&c))throw std::runtime_error("下载地址无效");std::wstring host(c.lpszHostName,c.dwHostNameLength),part(c.lpszUrlPath,c.dwUrlPathLength);if(c.dwExtraInfoLength)part.append(c.lpszExtraInfo,c.dwExtraInfoLength);session=WinHttpOpen(L"Mozilla/5.0 PotPlayerSubtitleDownload/3.0",direct?WINHTTP_ACCESS_TYPE_NO_PROXY:WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,0,0,0);if(!session)throw std::runtime_error("网络组件无法启动");WinHttpSetTimeouts(session,15000,15000,host==L"127.0.0.1"?600000:90000,host==L"127.0.0.1"?600000:90000);connect=WinHttpConnect(session,host.c_str(),c.nPort,0);request=WinHttpOpenRequest(connect,method,part.c_str(),0,0,WINHTTP_DEFAULT_ACCEPT_TYPES,c.nScheme==INTERNET_SCHEME_HTTPS?WINHTTP_FLAG_SECURE:0);if(!request)throw std::runtime_error("网络请求失败");}
 DWORD start(const std::string& body={},const std::wstring& headers={}){if(!WinHttpSendRequest(request,headers.c_str(),(DWORD)headers.size(),body.empty()?0:(LPVOID)body.data(),(DWORD)body.size(),(DWORD)body.size(),0)||!WinHttpReceiveResponse(request,0))throw std::runtime_error("网络连接失败（"+std::to_string(GetLastError())+"）");DWORD status=0,n=sizeof status;WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,0,&status,&n,0);return status;}
 std::string all(){std::string r;char b[65536];DWORD n;while(WinHttpReadData(request,b,sizeof b,&n)&&n){r.append(b,n);if(r.size()>32*1024*1024)throw std::runtime_error("网络返回过大");}return r;}
};
}

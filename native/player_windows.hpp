#pragma once
#include "core.hpp"
using namespace oc;
static DWORD pidof(HWND h){DWORD p=0;GetWindowThreadProcessId(h,&p);return p;}
static std::wstring cls(HWND h){wchar_t b[128]={};GetClassNameW(h,b,128);return b;}
static std::vector<HWND> windows(HWND parent=nullptr){std::vector<HWND> v;auto f=[](HWND h,LPARAM p)->BOOL{((std::vector<HWND>*)p)->push_back(h);return TRUE;};if(parent)EnumChildWindows(parent,f,(LPARAM)&v);else EnumWindows(f,(LPARAM)&v);return v;}
static void start_hidden(std::vector<std::wstring> args){STARTUPINFOW si={sizeof si};PROCESS_INFORMATION pi={};auto cmd=command(args);if(!CreateProcessW(args[0].c_str(),cmd.data(),0,0,FALSE,CREATE_NO_WINDOW,0,self().parent_path().c_str(),&si,&pi))throw std::runtime_error("无法启动原生助手");CloseHandle(pi.hProcess);CloseHandle(pi.hThread);}
static void stdout_text(const std::string& value){DWORD written;WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),value.data(),(DWORD)value.size(),&written,0);}

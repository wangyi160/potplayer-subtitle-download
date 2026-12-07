#pragma once
#include "core.hpp"
#include <winver.h>

namespace setup_player {
using namespace oc;
struct Version {
    WORD major=0,minor=0,build=0,revision=0;
    bool known=false;
    bool meets_minimum()const{return known && (major>1 || (major==1 && minor>=7));}
    std::wstring display()const{
        if(!known)return L"未知";
        auto value=std::to_wstring(major)+L"."+std::to_wstring(minor)+L"."+std::to_wstring(build);
        if(revision)value+=L"."+std::to_wstring(revision);
        return value;
    }
};
inline Version file_version(const fs::path& file){
    DWORD ignored=0,size=GetFileVersionInfoSizeW(file.c_str(),&ignored);
    if(!size || size>4*1024*1024)return {};
    std::vector<BYTE> bytes(size);VS_FIXEDFILEINFO* info=nullptr;UINT length=0;
    if(!GetFileVersionInfoW(file.c_str(),0,size,bytes.data()) ||
       !VerQueryValueW(bytes.data(),L"\\",reinterpret_cast<void**>(&info),&length) ||
       length<sizeof *info || info->dwSignature!=VS_FFI_SIGNATURE ||
       !(info->dwFileVersionMS || info->dwFileVersionLS))return {};
    return {HIWORD(info->dwFileVersionMS),LOWORD(info->dwFileVersionMS),
            HIWORD(info->dwFileVersionLS),LOWORD(info->dwFileVersionLS),true};
}
inline Version version(const fs::path& player){
    auto result=file_version(player/L"PotPlayer64.dll");
    return result.known?result:file_version(player/L"PotPlayerMini64.exe");
}
inline fs::path validate(fs::path player){
    player=fs::absolute(player).lexically_normal().make_preferred();DWORD type=0;
    if(!GetBinaryTypeW((player/L"PotPlayerMini64.exe").c_str(),&type) || type!=SCS_64BIT_BINARY ||
       !fs::is_regular_file(player/L"PotPlayer64.dll"))
        throw std::runtime_error("请选择原版 64 位 PotPlayer 的安装文件夹");
    return player;
}
inline void require_supported(const fs::path& player){
    auto v=version(player);
    if(!v.known)throw std::runtime_error("无法读取 PotPlayer 版本，请重新选择或更新播放器");
    if(!v.meets_minimum())throw std::runtime_error("检测到 PotPlayer "+utf8(v.display())+"，版本低于 1.7，请先升级播放器");
}
inline std::wstring registry_text(HKEY key,const wchar_t* name){
    DWORD size=0,type=0;
    if(RegQueryValueExW(key,name,nullptr,&type,nullptr,&size)!=ERROR_SUCCESS ||
       (type!=REG_SZ && type!=REG_EXPAND_SZ) || size>65534 || size%sizeof(wchar_t))return {};
    std::vector<wchar_t> buffer(size/sizeof(wchar_t)+1,0);
    if(RegQueryValueExW(key,name,nullptr,&type,reinterpret_cast<BYTE*>(buffer.data()),&size)!=ERROR_SUCCESS)return {};
    std::wstring value=buffer.data();
    if(type==REG_EXPAND_SZ){
        auto count=ExpandEnvironmentStringsW(value.c_str(),nullptr,0);
        if(count && count<=32768){std::vector<wchar_t> expanded(count);if(ExpandEnvironmentStringsW(value.c_str(),expanded.data(),count))value=expanded.data();}
    }
    return value;
}
inline fs::path registry_path(std::wstring value,bool icon=false){
    auto first=value.find_first_not_of(L" \t");if(first==std::wstring::npos)return {};
    value.erase(0,first);value.erase(value.find_last_not_of(L" \t")+1);
    if(value.front()==L'"'){
        auto end=value.find(L'"',1);if(end==std::wstring::npos)return {};
        value=value.substr(1,end-1);
    }else if(icon){
        auto comma=value.rfind(L',');if(comma!=std::wstring::npos)value.erase(comma);
    }
    fs::path path(value);
    return lower(path.extension().wstring())==L".exe"?path.parent_path():path;
}
inline std::vector<fs::path> detect(){
    std::vector<fs::path> candidates;
    // Running portable players can be found without scanning the user's drives.
    Handle processes(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));PROCESSENTRY32W process{sizeof process};
    if(Process32FirstW(processes,&process))do{
        if(_wcsicmp(process.szExeFile,L"PotPlayerMini64.exe")==0){
            auto exe=process_path(process.th32ProcessID);if(!exe.empty())candidates.push_back(exe.parent_path());
        }
    }while(Process32NextW(processes,&process));
    for(HKEY hive:{HKEY_CURRENT_USER,HKEY_LOCAL_MACHINE})for(REGSAM view:{KEY_WOW64_64KEY,KEY_WOW64_32KEY}){
        HKEY key=nullptr;
        if(RegOpenKeyExW(hive,L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\PotPlayerMini64.exe",0,KEY_READ|view,&key)==ERROR_SUCCESS){
            auto path=registry_path(registry_text(key,nullptr));if(!path.empty())candidates.push_back(path);RegCloseKey(key);
        }
        for(auto name:{L"Software\\DAUM\\PotPlayerMini64",L"Software\\DAUM\\PotPlayer64"}){
            if(RegOpenKeyExW(hive,name,0,KEY_READ|view,&key)!=ERROR_SUCCESS)continue;
            for(auto field:{L"ProgramPath",L"InstallPath",L"Path"}){
                auto path=registry_path(registry_text(key,field));if(!path.empty())candidates.push_back(path);
            }
            RegCloseKey(key);
        }
        if(RegOpenKeyExW(hive,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall",0,KEY_READ|view,&key)==ERROR_SUCCESS){
            for(DWORD i=0;;++i){
                wchar_t name[256];DWORD length=256;
                auto result=RegEnumKeyExW(key,i,name,&length,nullptr,nullptr,nullptr,nullptr);
                if(result==ERROR_NO_MORE_ITEMS)break;if(result!=ERROR_SUCCESS)continue;
                HKEY child=nullptr;if(RegOpenKeyExW(key,name,0,KEY_READ|view,&child)!=ERROR_SUCCESS)continue;
                if(lower(registry_text(child,L"DisplayName")).find(L"potplayer")!=std::wstring::npos){
                    for(auto field:{L"InstallLocation",L"DisplayIcon"}){
                        auto path=registry_path(registry_text(child,field),wcscmp(field,L"DisplayIcon")==0);
                        if(!path.empty())candidates.push_back(path);
                    }
                }
                RegCloseKey(child);
            }
            RegCloseKey(key);
        }
    }
    for(auto name:{L"ProgramFiles",L"ProgramW6432",L"ProgramFiles(x86)"}){
        auto base=env(name);if(base.empty())continue;
        candidates.push_back(base/L"DAUM/PotPlayer");candidates.push_back(base/L"PotPlayer");
    }
    auto local=env(L"LOCALAPPDATA");
    if(!local.empty())for(auto folder:{L"Programs/PotPlayer",L"Programs/DAUM/PotPlayer",L"PotPlayer"})candidates.push_back(local/folder);
    std::set<std::wstring> seen;std::vector<fs::path> result;
    for(auto path:candidates)try{
        path=validate(path);if(seen.insert(lower(path.wstring())).second)result.push_back(path);
    }catch(...){}
    // Prefer an installable copy while retaining old copies for an upgrade prompt.
    std::stable_partition(result.begin(),result.end(),[](const fs::path& p){return version(p).meets_minimum();});
    return result;
}
}

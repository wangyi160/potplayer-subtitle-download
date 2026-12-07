#include "core.hpp"
#include <commctrl.h>
#include <commdlg.h>
#include <setupapi.h>
#include <regex>
using namespace oc;
static const wchar_t* Product=L"PotPlayer 字幕下载与微调";
static const wchar_t* VersionFolder=L"1.1.0";
static const wchar_t* Completion=L"安装完成。右键一级菜单选择“搜索在线字幕…”或“歌词对轴…”。";
static const wchar_t* MenuName=L"SubtitleDownload.xml";
static const std::vector<fs::path> Targets={L"Extension/Subtitle/Search/SubtitleSearch - SubtitleCat.as",L"Menus/SubtitleDownload.xml"};
static std::wstring requestedUrl;
static const wchar_t* DefaultService=L"http://45.38.190.187:18761";
static std::string service_url(std::wstring url){
 while(!url.empty()&&url.back()==L'/')url.pop_back();
 URL_COMPONENTS c{sizeof c};c.dwHostNameLength=c.dwUserNameLength=c.dwPasswordLength=(DWORD)-1;
 if(url.empty() || url.find_first_of(L" \r\n\t?#")!=std::wstring::npos || !WinHttpCrackUrl(url.c_str(),0,0,&c) || !c.dwHostNameLength ||
    c.dwUserNameLength || c.dwPasswordLength || (c.nScheme!=INTERNET_SCHEME_HTTP && c.nScheme!=INTERNET_SCHEME_HTTPS))
    throw std::runtime_error("请输入完整的 HTTP 或 HTTPS 字幕服务地址");
 return utf8(url);
}
static const wchar_t* Registry=L"Software\\DAUM\\PotPlayerMini64\\Settings";
static std::string hex(const std::string& data){static const char* digits="0123456789abcdef";std::string r;for(unsigned char c:data){r+=digits[c>>4];r+=digits[c&15];}return r;}
static std::string unhex(const std::string& data){if(data.size()%2)throw std::runtime_error("备份格式无效");std::string r;auto value=[](char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;throw std::runtime_error("备份字符无效");};for(size_t i=0;i<data.size();i+=2)r+=(char)(value(data[i])*16+value(data[i+1]));return r;}
static Json file_state(const fs::path& p){if(!fs::exists(p))return {{"exists",false},{"sha",""},{"data",""}};if(!fs::is_regular_file(p)||fs::is_symlink(p))throw std::runtime_error("目标不是普通文件");auto body=read(p);return {{"exists",true},{"sha",hash_data(body)},{"data",hex(body)}};}
static Json bytes_state(const std::string& body){return {{"exists",true},{"sha",hash_data(body)},{"data",hex(body)}};}
static void put_state(const fs::path& p,const Json& state){if(!state.at("exists").get<bool>()){std::error_code ec;fs::remove(p,ec);if(ec)throw std::system_error(ec);return;}auto data=unhex(state.at("data"));if(hash_data(data)!=state.at("sha"))throw std::runtime_error("文件内容校验失败");write(p,data);}
static std::string id(const fs::path& p){return hash_data(utf8(lower(fs::absolute(p).wstring()))).substr(0,12);}
static fs::path install_root(const fs::path& player){return env(L"LOCALAPPDATA")/L"Programs/PotPlayerSubtitleDownload"/wide(id(player));}
static fs::path validate(fs::path p){p=fs::absolute(p).lexically_normal().make_preferred();DWORD type=0;if(!GetBinaryTypeW((p/L"PotPlayerMini64.exe").c_str(),&type)||type!=SCS_64BIT_BINARY||!fs::is_regular_file(p/L"PotPlayer64.dll"))throw std::runtime_error("请选择原版 64 位 PotPlayer 的安装文件夹");return p;}
static void closed(const fs::path& player){Handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));PROCESSENTRY32W p={sizeof p};if(Process32FirstW(snap,&p))do{if(_wcsicmp(p.szExeFile,L"PotPlayerMini64.exe")==0&&lower(process_path(p.th32ProcessID).wstring())==lower((player/L"PotPlayerMini64.exe").wstring()))throw std::runtime_error("请先关闭这个 PotPlayer，再点击安装或卸载");}while(Process32NextW(snap,&p));}
static std::vector<fs::path> detect(){std::vector<fs::path> candidates;for(HKEY hive:{HKEY_CURRENT_USER,HKEY_LOCAL_MACHINE})for(REGSAM view:{KEY_WOW64_64KEY,KEY_WOW64_32KEY}){HKEY k;if(RegOpenKeyExW(hive,L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\PotPlayerMini64.exe",0,KEY_READ|view,&k)==0){wchar_t b[32768]={};DWORD n=sizeof b;if(RegQueryValueExW(k,0,0,0,(BYTE*)b,&n)==0){std::wstring value=b;if(value.size()>1&&value.front()==L'"'&&value.back()==L'"')value=value.substr(1,value.size()-2);candidates.push_back(fs::path(value).parent_path());}RegCloseKey(k);}}candidates.push_back(env(L"ProgramFiles")/L"DAUM/PotPlayer");candidates.push_back(env(L"ProgramFiles")/L"PotPlayer");std::set<std::wstring> seen;std::vector<fs::path> result;for(auto p:candidates)try{p=validate(p);if(seen.insert(lower(p.wstring())).second)result.push_back(p);}catch(...){}return result;}
static Json setting(const fs::path& player,const wchar_t* name){auto ini=player/L"PotPlayerMini64.ini";if(fs::exists(ini)){wchar_t b[32768];GetPrivateProfileStringW(L"Settings",name,L"{MISSING-ONECLICK}",b,32768,ini.c_str());return {{"exists",std::wstring(b)!=L"{MISSING-ONECLICK}"},{"value",utf8(b)},{"ini",true}};}HKEY key;DWORD type=0,size=0;LONG err=RegOpenKeyExW(HKEY_CURRENT_USER,Registry,0,KEY_QUERY_VALUE,&key);if(err!=0)return {{"exists",false},{"ini",false}};err=RegQueryValueExW(key,name,0,&type,0,&size);std::string data(size,0);if(err==0)err=RegQueryValueExW(key,name,0,&type,(BYTE*)data.data(),&size);RegCloseKey(key);return {{"exists",err==0},{"ini",false},{"type",type},{"data",hex(data)}};}
static void setting_write(const fs::path& player,const wchar_t* name,const Json& value){if(value.at("ini").get<bool>()){auto text=wide(value.value("value",std::string()));if(!WritePrivateProfileStringW(L"Settings",name,value.at("exists").get<bool>()?text.c_str():nullptr,(player/L"PotPlayerMini64.ini").c_str()))throw std::runtime_error("无法保存原生设置");return;}HKEY key;if(RegCreateKeyExW(HKEY_CURRENT_USER,Registry,0,0,0,KEY_SET_VALUE,0,&key,0))throw std::runtime_error("无法保存播放器菜单设置");LONG err;if(!value.at("exists").get<bool>())err=RegDeleteValueW(key,name);else{auto data=unhex(value.at("data"));err=RegSetValueExW(key,name,0,value.at("type"),(BYTE*)data.data(),(DWORD)data.size());}RegCloseKey(key);if(err!=0&&err!=ERROR_FILE_NOT_FOUND)throw std::runtime_error("原生设置写入失败");}
static Json setting_text(const fs::path& player,const std::wstring& value){if(fs::exists(player/L"PotPlayerMini64.ini"))return {{"exists",true},{"ini",true},{"value",utf8(value)}};std::string data((const char*)value.c_str(),(value.size()+1)*2);return {{"exists",true},{"ini",false},{"type",REG_SZ},{"data",hex(data)}};}
static std::wstring selected_menu(const fs::path& player){auto s=setting(player,L"LastMenuName");if(!s.at("exists").get<bool>())return {};if(s.at("ini").get<bool>())return wide(s.at("value"));auto data=unhex(s.at("data"));if(s.at("type")!=REG_SZ||data.size()<2||data.size()%2)return {};return std::wstring((wchar_t*)data.data(),data.size()/2-1);}
static void apply(const Json& plan){if(plan.at("product")!="PotPlayerSubtitleDownload"||plan.at("files").size()!=Targets.size())throw std::runtime_error("安装计划无效");auto player=validate(path(plan.at("player")));closed(player);Json previous;for(auto rel:Targets){auto key=str(rel);if(!plan.at("files").contains(key))throw std::runtime_error("安装目标无效");auto target=player/rel;auto resolved=fs::weakly_canonical(target);auto prefix=lower(fs::weakly_canonical(player).wstring())+L"\\";if(lower(resolved.wstring()).rfind(prefix,0)!=0)throw std::runtime_error("安装目标越界");previous[key]=file_state(target);if(previous[key]["sha"]!=plan["files"][key]["expected"])throw std::runtime_error("插件文件已发生变化，请重新运行安装程序");auto desired=plan["files"][key]["state"];if(desired["exists"].get<bool>()&&hash_data(unhex(desired["data"]))!=desired["sha"])throw std::runtime_error("安装内容校验失败");}std::vector<fs::path> changed;try{for(auto rel:Targets){if(previous[str(rel)]["sha"]==plan["files"][str(rel)]["state"]["sha"])continue;put_state(player/rel,plan["files"][str(rel)]["state"]);changed.push_back(rel);}}catch(...){for(auto it=changed.rbegin();it!=changed.rend();++it)put_state(player/(*it),previous[str(*it)]);throw;}}
static void commit(const Json& plan,const fs::path& root,bool elevate=true){try{apply(plan);return;}catch(const std::system_error& e){if(!elevate||(e.code().value()!=ERROR_ACCESS_DENIED&&e.code().value()!=EACCES&&e.code().value()!=EPERM))throw;}
 auto file=root/L"transaction.json";save(file,plan);fs::remove(root/L"transaction-result.json");SHELLEXECUTEINFOW info={sizeof info};auto exe=self().wstring(),parameters=command({L"--apply-plan",file.wstring()});info.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC;info.lpVerb=L"runas";info.lpFile=exe.c_str();info.lpParameters=parameters.c_str();info.nShow=SW_HIDE;if(!ShellExecuteExW(&info))throw std::runtime_error("Windows 管理员确认未完成，未修改播放器");Handle process(info.hProcess);WaitForSingleObject(process,INFINITE);auto result=json(root/L"transaction-result.json");if(!result.value("ok",false))throw std::runtime_error(result.value("error",std::string("管理员安装步骤未完成")));}
static UINT CALLBACK cab_callback(PVOID context,UINT message,UINT_PTR p1,UINT_PTR){if(message==SPFILENOTIFY_FILEINCABINET){auto item=(FILE_IN_CABINET_INFO_W*)p1;std::wstring name=item->NameInCabinet;if(name!=L"subtitle-tools.exe"&&name!=L"SubtitleToolsPanel.dll"&&name!=L"SubtitleSearch - SubtitleCat.as"&&name!=L"payload-manifest.json"&&name!=L"THIRD-PARTY.txt")return FILEOP_ABORT;auto target=(*(fs::path*)context)/name;wcsncpy_s(item->FullTargetName,MAX_PATH,target.c_str(),_TRUNCATE);return FILEOP_DOIT;}return NO_ERROR;}
static Json unpack(const fs::path& dest){auto resource=FindResourceW(0,MAKEINTRESOURCEW(101),RT_RCDATA);if(!resource)throw std::runtime_error("安装资源缺失");DWORD size=SizeofResource(0,resource);auto data=(char*)LockResource(LoadResource(0,resource));auto cabinet=dest/L"payload.cab";fs::create_directories(dest);write(cabinet,std::string(data,size));fs::path out=dest;if(!SetupIterateCabinetW(cabinet.c_str(),0,cab_callback,&out))throw std::runtime_error("安装资源解包失败");fs::remove(cabinet);auto manifest=json(dest/L"payload-manifest.json");for(auto& entry:manifest.at("files").items())if(hash_file(dest/path(entry.key()))!=entry.value())throw std::runtime_error("安装资源校验失败");return manifest;}
static std::string menu(const fs::path& player){auto previous=selected_menu(player);std::string xml;if(!previous.empty()&&fs::path(previous).filename()==previous&&fs::is_regular_file(player/L"Menus"/previous)){xml=read(player/L"Menus"/previous);while(xml.rfind("\xef\xbb\xbf",0)==0)xml.erase(0,3);if(xml.size()>2&&(BYTE)xml[0]==255&&(BYTE)xml[1]==254)xml=utf8(std::wstring((wchar_t*)(xml.data()+2),(xml.size()-2)/2));}if(xml.empty()){xml="<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<Menu Title=\"字幕下载菜单\">\n";for(auto id:{"ID_BASE_OPEN","CMD_POPUPMENU_OPEN","CMD_POPUPMENU_FAVORITE","ID_CLOSE_MEDIA","","CMD_POPUPMENU_VISUAL","CMD_POPUPMENU_TV","CMD_POPUPMENU_DVD","CMD_POPUPMENU_PLAY","CMD_POPUPMENU_CAPTION","CMD_POPUPMENU_VIDEO","CMD_POPUPMENU_AUDIO","CMD_POPUPMENU_FILTER","CMD_POPUPMENU_SKIN","CMD_POPUPMENU_ETC","","CMD_POPUPMENU_PANSCAN","CMD_POPUPMENU_RATIO","CMD_POPUPMENU_SIZE","ID_FULLSCREEN","ID_FULL_FIT_SCREEN","","ID_OPTION_WINDOW","ID_PLAYLIST_WINDOW","ID_CONTROL_BOX_WINDOW","ID_PLAYINFO_WINDOW","ID_APP_ABOUT","","ID_APP_EXIT"})xml+=std::string("  <MenuItem CmdID=\"")+id+"\" />\n";xml+="</Menu>\n";}xml=std::regex_replace(xml,std::regex("[ \\t]*<MenuItem[^>]*SubtitleDownload=\"1\"[^>]*/>[ \\t]*\\r?\\n?"),"");size_t start=xml.find("<Menu ");if(start==std::string::npos)start=xml.find("<Menu>");if(start==std::string::npos)throw std::runtime_error("现有菜单格式无效，已保留");start=xml.find('>',start);std::string items;
 xml=std::regex_replace(xml,std::regex(R"menu([ \t]*<MenuItem[^>]*CmdID="(?:ID_CAPTION_DOWNLOAD|ID_CAPTION_EXPLORER)"[^>]*OneClick="1"[^>]*/>[ \t]*\r?\n?)menu"),"");
 auto item=[&](const char* cmd,const char* title){items+="\n  <MenuItem CmdID=\""+std::string(cmd)+"\" Name=\""+title+"\" SubtitleDownload=\"1\" />";};
 item("ID_CAPTION_DOWNLOAD","搜索在线字幕…");item("ID_CAPTION_EXPLORER","歌词对轴…");
 items+="\n  <MenuItem CmdID=\"\" SubtitleDownload=\"1\" />";xml.insert(start+1,items);return xml;}
static std::string script_path(const fs::path& file,const std::string& marker,const fs::path& target) {
 auto script=read(file);
 auto pos=script.find(marker);
 if(pos==std::string::npos)throw std::runtime_error("扩展模板无效");
 script.replace(pos,marker.size(),Json(str(target)).dump());
 return script;
}
static std::wstring regkey(const fs::path& player){
 return std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\PotPlayerSubtitleDownload-")+wide(id(player));
}
static void register_package(const fs::path& player,const fs::path& root,bool install){
 auto keyname=regkey(player);
 if(!install){RegDeleteKeyW(HKEY_CURRENT_USER,keyname.c_str());return;}
 auto file=root/L"Uninstall.exe";
 if(self()!=file)write(file,read(self()));
 HKEY key;
 if(RegCreateKeyExW(HKEY_CURRENT_USER,keyname.c_str(),0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr))throw std::runtime_error("无法注册卸载入口");
 std::map<std::wstring,std::wstring> fields={{L"DisplayName",Product},{L"DisplayVersion",L"1.1.0"},{L"Publisher",L"字幕下载"},
    {L"InstallLocation",root.wstring()},{L"DisplayIcon",(player/L"PotPlayerMini64.exe").wstring()},{L"UninstallString",command({file.wstring(),L"--uninstall",root.wstring()})}};
 for(auto& kv:fields){auto err=RegSetValueExW(key,kv.first.c_str(),0,REG_SZ,(BYTE*)kv.second.c_str(),(DWORD)(kv.second.size()+1)*2);
   if(err){RegCloseKey(key);throw std::runtime_error("无法保存卸载入口");}}
 RegCloseKey(key);
}
static void remove_payload(const fs::path& folder){
 if(!fs::is_directory(folder) || fs::is_symlink(folder))return;
 // Only delete the known files installed by this component.
 std::error_code ec;
 for(auto name:{L"subtitle-tools.exe",L"SubtitleToolsPanel.dll",L"SubtitleSearch - SubtitleCat.as",L"addon.json",L"payload-manifest.json",L"THIRD-PARTY.txt"})
   fs::remove(folder/name,ec);
 fs::remove(folder,ec);
}
static Json configure(fs::path player,fs::path root,bool registration,bool adding,std::function<void(std::wstring)> status={}){
 player=validate(player);closed(player);
 if(root.empty())root=install_root(player);
 root=fs::absolute(root).lexically_normal().make_preferred();
 NamedLock lock(L"Local\\PotPlayer.SubtitleDownload.Setup."+wide(id(player)));
 auto marker=root/L"installation.json";Json old=json(marker);
 if(!old.empty()&&(old.value("product",std::string())!="PotPlayerSubtitleDownload"||
     path(old.at("player"))!=player||path(old.at("root"))!=root))throw std::runtime_error("安装目录记录不匹配");
 if(old.empty()&&fs::exists(root)&&!fs::is_empty(root))throw std::runtime_error("安装目录已有其他文件");
 bool installed=old.value("state",std::string())=="installed";
 if(!adding&&!installed)throw std::runtime_error("此播放器没有安装字幕下载插件");
 fs::create_directories(root);
 auto version=root/L"versions"/VersionFolder;
 auto prefs=registration?local()/L"Settings"/wide(id(player)):root/L"Settings";
 fs::create_directories(prefs);
 Json before={{"LastMenuName",setting(player,L"LastMenuName")}};
 auto originalSettings=installed?old.at("original_settings"):before;
 Json current=Json::object();
 for(auto rel:Targets)current[str(rel)]=file_state(player/rel);
 auto originals=installed?old.at("original_files"):current;
 auto previous=installed?old.at("installed_files"):Json::object();
 for(auto& kv:previous.items())if(current.at(kv.key()).at("sha")!=kv.value().at("sha"))
    throw std::runtime_error("已安装的菜单或扩展在外部被修改，请先保留修改再更新");
 const auto config=prefs/L"subtitle-service.json";
 Json endpoint;
 if(adding&&(!requestedUrl.empty()||!fs::exists(config)))
    endpoint={{"url",service_url(requestedUrl.empty()?DefaultService:requestedUrl)}};
 Json desired=current,owned=Json::object();
 auto provider=str(Targets[0]),menukey=str(Targets[1]);
 if(adding){
   if(status)status(L"正在安装字幕下载组件…");
   auto manifest=unpack(version);
   if(manifest.value("component",std::string())!="download")throw std::runtime_error("安装资源组件不匹配");
   save(version/L"addon.json",{{"player",str(player)},{"settings",str(prefs)}});
   auto script=script_path(version/L"SubtitleSearch - SubtitleCat.as","\"@@HELPER_PATH@@\"",version/L"subtitle-tools.exe");
   owned[provider]=desired[provider]=bytes_state("\xef\xbb\xbf"+script);
   owned[menukey]=desired[menukey]=bytes_state("\xef\xbb\xbf"+menu(player));
 }else{
   for(const auto& kv:previous.items())desired[kv.key()]=originals.at(kv.key());
 }
 Json plan={{"product","PotPlayerSubtitleDownload"},{"player",str(player)},{"files",Json::object()}},rollback=plan;
 for(auto rel:Targets){
   auto k=str(rel);
   plan["files"][k]={{"expected",current[k]["sha"]},{"state",desired[k]}};
   rollback["files"][k]={{"expected",desired[k]["sha"]},{"state",current[k]}};
 }
 Json record={{"product","PotPlayerSubtitleDownload"},{"version","1.1.0"},{"root",str(root)},
   {"player",str(player)},{"settings",str(prefs)},{"original_files",originals},
   {"original_settings",originalSettings},{"installed_files",owned},{"state",adding?"installed":"uninstalled"}};
 if(status)status(L"正在更新播放器菜单…");
 commit(plan,root);
 try{
   setting_write(player,L"LastMenuName",adding?setting_text(player,MenuName):originalSettings.at("LastMenuName"));
   if(registration)register_package(player,root,adding);
   if(!endpoint.is_null())save(config,endpoint);
   save(marker,record);
 }catch(...){
   commit(rollback,root);
   setting_write(player,L"LastMenuName",before.at("LastMenuName"));
   throw;
 }
 if(!adding)remove_payload(version);
 if(status)status(Completion);
 return record;
}
static Json install(fs::path player,fs::path root={},bool registration=true,std::function<void(std::wstring)> status={}){
 return configure(player,root,registration,true,status);
}
static Json uninstall(const fs::path& root,bool registration=true){
 auto marker=json(root/L"installation.json");return configure(path(marker.at("player")),root,registration,false);
}
struct UI {HWND window=nullptr,combo=nullptr,endpoint=nullptr,status=nullptr,button=nullptr,browse=nullptr;HFONT font=nullptr;std::vector<fs::path> players;fs::path remove,installed;std::thread worker;bool busy=false,removed=false;};
static LRESULT CALLBACK window_proc(HWND h,UINT message,WPARAM wp,LPARAM lp){auto p=(UI*)GetWindowLongPtrW(h,GWLP_USERDATA);if(message==WM_NCCREATE){p=(UI*)((CREATESTRUCTW*)lp)->lpCreateParams;SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)p);p->window=h;}if(!p)return DefWindowProcW(h,message,wp,lp);if(message==WM_COMMAND){if(LOWORD(wp)==101){wchar_t pathbuf[32768]={};OPENFILENAMEW ofn={sizeof ofn};ofn.hwndOwner=h;ofn.lpstrFilter=L"PotPlayer 64 位\0PotPlayerMini64.exe\0\0";ofn.lpstrFile=pathbuf;ofn.nMaxFile=32768;ofn.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;if(GetOpenFileNameW(&ofn)){SetWindowTextW(p->combo,fs::path(pathbuf).parent_path().c_str());}return 0;}if(LOWORD(wp)==102&&!p->busy){if(p->removed){DestroyWindow(h);return 0;}if(!p->installed.empty()){ShellExecuteW(h,L"open",(p->installed/L"PotPlayerMini64.exe").c_str(),0,p->installed.c_str(),SW_SHOWNORMAL);DestroyWindow(h);return 0;}fs::path player=text(p->combo);if(p->endpoint)requestedUrl=text(p->endpoint);p->busy=true;EnableWindow(p->button,FALSE);EnableWindow(p->browse,FALSE);p->worker=std::thread([p,player]{try{Json record;if(p->remove.empty())record=install(player,{},true,[p](std::wstring s){PostMessageW(p->window,WM_APP+1,0,(LPARAM)new std::wstring(s));});else record=uninstall(p->remove);PostMessageW(p->window,WM_APP+2,1,(LPARAM)new std::wstring(wide(record.at("player"))));}catch(const std::exception& e){PostMessageW(p->window,WM_APP+2,0,(LPARAM)new std::wstring(wide(e.what())));}});return 0;}}
 if(message==WM_APP+1){std::unique_ptr<std::wstring> s((std::wstring*)lp);SetWindowTextW(p->status,s->c_str());return 0;}if(message==WM_APP+2){if(p->worker.joinable())p->worker.join();p->busy=false;std::unique_ptr<std::wstring> s((std::wstring*)lp);EnableWindow(p->button,TRUE);EnableWindow(p->browse,TRUE);if(wp){if(!p->remove.empty()){SetWindowTextW(p->status,L"卸载完成。");SetWindowTextW(p->button,L"关闭");p->removed=true;}else{p->installed=*s;SetWindowTextW(p->button,L"打开 PotPlayer");SetWindowTextW(p->status,Completion);}}else SetWindowTextW(p->status,s->c_str());return 0;}if(message==WM_CLOSE){if(!p->busy)DestroyWindow(h);return 0;}if(message==WM_DESTROY){PostQuitMessage(0);return 0;}return DefWindowProcW(h,message,wp,lp);}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int){std::vector<std::wstring> args;try{int count;auto values=CommandLineToArgvW(GetCommandLineW(),&count);args.assign(values,values+count);LocalFree(values);auto option=[&](const std::wstring& name){auto i=std::find(args.begin(),args.end(),name);return i!=args.end()&&i+1!=args.end()?*(i+1):L"";};auto flag=[&](const std::wstring& name){return std::find(args.begin(),args.end(),name)!=args.end();};auto plan=option(L"--apply-plan");if(!plan.empty()){Json outcome;try{apply(json(plan));outcome={{"ok",true}};}catch(const std::exception& e){outcome={{"ok",false},{"error",e.what()}};}save(fs::path(plan).parent_path()/L"transaction-result.json",outcome);return outcome["ok"].get<bool>()?0:1;}requestedUrl=option(L"--service-url");auto remove=option(L"--uninstall");if(flag(L"--silent")){auto player=option(L"--player-dir");auto result=remove.empty()?install(player,option(L"--install-root"),!flag(L"--no-register")):uninstall(remove,!flag(L"--no-register"));return 0;}
 SetProcessDPIAware();UI ui;ui.players=detect();ui.remove=remove;WNDCLASSW wc={};wc.lpfnWndProc=window_proc;wc.hInstance=instance;wc.hCursor=LoadCursorW(0,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);wc.lpszClassName=L"PotPlayerSubtitleDownloadSetup";RegisterClassW(&wc);ui.font=CreateFontW(-16,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");auto h=CreateWindowExW(0,wc.lpszClassName,(std::wstring(Product)+L" · "+(remove.empty()?L"安装":L"卸载")).c_str(),WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,670,(remove.empty()?358:305),0,0,instance,&ui);auto control=[&](const wchar_t* cls,const wchar_t* text,DWORD style,int x,int y,int w,int ht,int id=0){auto c=CreateWindowExW(cls==std::wstring(L"EDIT")?WS_EX_CLIENTEDGE:0,cls,text,WS_CHILD|WS_VISIBLE|style,x,y,w,ht,h,(HMENU)(INT_PTR)id,instance,0);SendMessageW(c,WM_SETFONT,(WPARAM)ui.font,TRUE);return c;};control(L"STATIC",Product,0,24,22,610,28);control(L"STATIC",remove.empty()?L"从一级菜单下载字幕、拖动对轴、微调并记住偏移。":L"卸载后恢复安装前的菜单和扩展。",0,24,60,610,24);ui.combo=control(L"EDIT",!ui.players.empty()?ui.players[0].c_str():L"",ES_AUTOHSCROLL|ES_READONLY,24,101,505,28);ui.browse=control(L"BUTTON",L"浏览…",BS_PUSHBUTTON|WS_TABSTOP,542,100,88,29,101);int extra=(remove.empty())?52:0;if(extra){std::wstring initial=DefaultService;if(!requestedUrl.empty())initial=requestedUrl;else if(!ui.players.empty()){auto cfg=json(local()/L"Settings"/wide(id(ui.players[0]))/L"subtitle-service.json");initial=wide(cfg.value("url",utf8(DefaultService)));}control(L"STATIC",L"字幕服务地址",0,24,150,106,24);ui.endpoint=control(L"EDIT",initial.c_str(),ES_AUTOHSCROLL|WS_TABSTOP,138,145,494,28,104);}ui.status=control(L"STATIC",remove.empty()?(!ui.players.empty()?L"已找到原版播放器。关闭播放器后点击安装。":L"请浏览选择 PotPlayerMini64.exe。"):L"请先关闭播放器。",0,24,146+extra,606,50);ui.button=control(L"BUTTON",remove.empty()?L"安装到此播放器":L"卸载",BS_DEFPUSHBUTTON|WS_TABSTOP,469,210+extra,161,32,102);if(!remove.empty()){ShowWindow(ui.combo,SW_HIDE);ShowWindow(ui.browse,SW_HIDE);}ShowWindow(h,SW_SHOW);MSG message;while(GetMessageW(&message,0,0,0)>0){if(!IsDialogMessageW(h,&message)){TranslateMessage(&message);DispatchMessageW(&message);}}DeleteObject(ui.font);return 0;
 }catch(const std::exception& e){try{save(local()/L"Native/setup-error.json",{{"error",e.what()}});}catch(...){}if(std::find(args.begin(),args.end(),L"--silent")==args.end())MessageBoxW(0,wide(e.what()).c_str(),Product,MB_OK|MB_ICONERROR);return 1;}}

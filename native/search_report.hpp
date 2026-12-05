#pragma once
#include "search_intent.hpp"
// Each provider invocation belongs to one player, one dialog and one search.
// The provider only passes our numeric ticket and counters on subsequent calls.
static int cat_report(const std::vector<std::wstring>& args,DWORD pid) {
 bool begin=args[1]==L"cat-search-begin";
 if(args.size()!=(begin?2u:7u))return 2;
 auto matches=[pid](HWND h){return pidof(h)==pid && GetDlgItem(h,3033) && GetDlgItem(h,3026) && GetDlgItem(h,3242);};
 HWND h=nullptr;
 UINT_PTR ticket=0, value=1;
 if(begin) {
  for(HWND candidate:windows())if(matches(candidate) && IsWindowVisible(candidate)){
   auto request=GetPropW(candidate,search_intent::pending);
   if(request){h=candidate;ticket=reinterpret_cast<UINT_PTR>(request);break;}
  }
  if(!h)return 0;
 }else{
  h=reinterpret_cast<HWND>(std::stoull(args[2]));
  if(!matches(h))return 0;
  ticket=std::stoull(args[3]);
  UINT_PTR phase=std::stoul(args[4]),count=std::stoul(args[5]),detail=std::stoul(args[6]);
  if(phase<2 || phase>8 || count>65535 || detail>65535)return 2;
  value=phase | (count<<8) | (detail<<24);
 }
 PostMessageW(h,RegisterWindowMessageW(L"SubtitleDownload.CatSearch.Changed"),ticket,value);
 if(begin){
  auto key=std::to_string(reinterpret_cast<UINT_PTR>(h))+" "+std::to_string(ticket);
  auto query=utf8(text(GetDlgItem(h,search_intent::queryId)));
  stdout_text(Json{{"ticket",key},{"query",query}}.dump(-1,' ',true));
 }
 return 0;
}

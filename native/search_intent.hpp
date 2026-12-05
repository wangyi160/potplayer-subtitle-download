#pragma once

namespace search_intent {
// The dialog owns this click until the next search or until it closes.
inline constexpr wchar_t pending[] = L"SubtitleDownload.CatSearch.ManualRequest";
inline constexpr int queryId = 46302;
inline std::wstring name(DWORD pid,UINT_PTR ticket){
    return L"PotPlayerSubtitleSearch-"+std::to_wstring(pid)+L"-"+std::to_wstring(ticket);
}
inline HANDLE openResult(DWORD pid,UINT_PTR ticket,bool create){
    auto file=oc::env(L"TEMP")/(name(pid,ticket)+L".tmp");
    return CreateFileW(file.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,create?CREATE_NEW:OPEN_EXISTING,FILE_ATTRIBUTE_TEMPORARY|(create?FILE_FLAG_DELETE_ON_CLOSE:0),nullptr);
}
}

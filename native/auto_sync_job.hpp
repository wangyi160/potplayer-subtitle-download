#pragma once
#include "auto_sync.hpp"


namespace oc::autosync {
struct Cancellation {
    std::atomic_bool stop{false};
};
struct CancelWatch {
    HANDLE wait=nullptr;
    static void CALLBACK signal(void* p,BOOLEAN){
        auto& state=*static_cast<Cancellation*>(p);state.stop=true;
    }
    CancelWatch(HANDLE event,Cancellation& state){
        if(!RegisterWaitForSingleObject(&wait,event,signal,&state,INFINITE,WT_EXECUTEONLYONCE))
            throw std::runtime_error("无法监听对轴取消事件");
    }
    ~CancelWatch(){if(wait)UnregisterWaitEx(wait,INVALID_HANDLE_VALUE);}
};
struct Scratch {
    fs::path dir;
    ~Scratch(){std::error_code ec;for(auto name:{L"analysis.wav.part",L"analysis.wav"})fs::remove(dir/name,ec);fs::remove(dir,ec);}
};
inline int job(const std::vector<std::wstring>& args,DWORD pid,const Json& addon){
    if(args.size()!=7)return 2;
    HWND playerWindow=(HWND)(UINT_PTR)std::stoull(args[2]),area=(HWND)(UINT_PTR)std::stoull(args[3]);
    UINT_PTR token=std::stoull(args[4]);
    fs::path player=path(addon.at("player"));
    auto alive=[&]{return pidof(playerWindow)==pid && pidof(area)==pid &&
        reinterpret_cast<UINT_PTR>(GetPropW(area,L"OneClick.AutoSync.Job"))==token;};
    if(!alive() || lower(process_path(pid).wstring())!=lower((player/L"PotPlayerMini64.exe").wstring()))return 3;
    auto label=[&](const std::wstring& s){if(alive())SendMessageTimeoutW(GetDlgItem(area,46203),WM_SETTEXT,0,(LPARAM)s.c_str(),SMTO_ABORTIFHUNG,500,nullptr);};
    try {
        size_t used=0;
        int baseOffset=std::stoi(args[6],&used);
        if(used!=args[6].size())throw std::runtime_error("字幕偏移参数无效");
        Cancellation state;
        auto& stop=state.stop;
        auto name=L"Local\\PotPlayerOneClick.Align."+std::to_wstring(pid)+L"."+std::to_wstring(token);
        Handle cancel(OpenEventW(SYNCHRONIZE,FALSE,name.c_str())),parent(OpenProcess(SYNCHRONIZE,FALSE,pid));
        if(!cancel.h||!parent.h)throw std::runtime_error("播放器已关闭");
        CancelWatch cancelWatch(cancel,state),exitWatch(parent,state);
        auto current=[&]{return media_path(pid,text(playerWindow));};
        auto media=current();
        if(media.empty())throw std::runtime_error("请先打开一个本地音视频文件");
        fs::path file=args[5];
        if(file.empty() || stop){label(L"已取消对轴");return 0;}
        if(lower(file.extension().wstring())!=L".srt")throw std::runtime_error("请选择 SRT 字幕");
        Subtitle sub(file);
        Vad vad;vad.open(player);
        Scratch scratch{local()/L"Native/SubtitleSync/Work"/std::to_wstring(token)};
        auto wav=scratch.dir/L"analysis.wav";
        const auto prefs=json(path(addon.at("settings"))/L"settings.json");
        PotAudio decoder(player);
        int delta=align_sampled(decoder,vad,media,wav,prefs.value("audio_track",0),sub,baseOffset,stop,label);
        if(stop||!alive()||media!=current())throw std::runtime_error("已取消或影片已切换，已保留原字幕");
        const auto key=hash_data(sub.original);
        if(hash_file(file)!=key)throw std::runtime_error("字幕在分析期间已更改，请重新对轴");
        if(std::abs(int64_t(delta)-baseOffset)>fineTuneRadiusMs)throw std::runtime_error("微调结果超出前后 5 秒范围");
        auto payload=wide(key)+L"\n"+std::to_wstring(delta)+L"\n"+file.wstring();
        COPYDATASTRUCT info{0x4F435341,(DWORD)((payload.size()+1)*sizeof(wchar_t)),payload.data()};
        DWORD_PTR result=0;
        if(stop || !alive() || media!=current())throw std::runtime_error("影片已切换或对轴已取消");
        if(!SendMessageTimeoutW(area,WM_COPYDATA,token,(LPARAM)&info,SMTO_ABORTIFHUNG,15000,&result) || !result)
            throw std::runtime_error("微调未应用，请确认字幕和手动偏移是否已改变");
        wchar_t summary[96]{};
        if(delta==baseOffset)wcscpy_s(summary,L"当前偏移已合适，已记住偏移");
        else swprintf_s(summary,L"已微调 %+.3f 秒，最终%s %.3f 秒，已记住",(delta-int64_t(baseOffset))/1000.,
                        delta<0?L"提前":L"延后",std::abs(double(delta))/1000.);
        label(summary);
        return 0;
    }catch(const std::exception& e){label(wide(e.what()));return 1;}
}
}

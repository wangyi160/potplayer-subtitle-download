#pragma once
#include "vad_api.hpp"
#include "pot_audio.hpp"
#include <cmath>

namespace oc::autosync {
constexpr int frameMs = 32; // Silero consumes 512 samples at 16 kHz.
struct Span { int start, end; };

// Read cue times for matching. Keep the original bytes for the offset key.
struct Subtitle {
    std::string original;
    std::vector<Span> cues;
    explicit Subtitle(const fs::path& file) {
        if (fs::file_size(file)>32*1024*1024) throw std::runtime_error("字幕文件过大");
        original=read(file);
        std::string data;int utf16=0;
        if(original.compare(0,2,"\xff\xfe")==0) utf16=1;
        if(original.compare(0,2,"\xfe\xff")==0) utf16=2;
        if(utf16) {
            if(original.size()%2) throw std::runtime_error("字幕编码不完整");
            for(size_t p=2;p<original.size();p+=2){
                unsigned char lo=original[p+(utf16==2)],hi=original[p+(utf16==1)];
                data+=!hi && lo<128?char(lo):'~';
            }
        } else data=original;
        static const std::regex clock(R"(^[ \t]*(\d{2,3}):(\d{2}):(\d{2})[,.](\d{3})[ \t]*-->[ \t]*(\d{2,3}):(\d{2}):(\d{2})[,.](\d{3})(?:[ \t].*)?$)");
        for(size_t p=0;p<data.size();){
            size_t end=data.find_first_of("\r\n",p);
            if(end==std::string::npos) end=data.size();
            auto line=data.substr(p,end-p);std::smatch m;
            if(std::regex_match(line,m,clock)){
                auto start=millis(m[1],m[2],m[3],m[4]),endMs=millis(m[5],m[6],m[7],m[8]);
                if(endMs<start || endMs>INT_MAX)throw std::runtime_error("字幕时间范围无效");
                int a=static_cast<int>(start),b=static_cast<int>(endMs);
                cues.push_back({a,b});
            } else if(line.find("-->")!=std::string::npos && line.find(':')<8)
                throw std::runtime_error("存在无法解析的时间码，已保留原字幕");
            p=end+1;
        }
        if(cues.size()<12)throw std::runtime_error("至少需要 12 条字幕才能可靠估算偏移");
    }
};

struct Vad {
    HMODULE dll=nullptr;
    whisper_vad_context* ctx=nullptr;
    decltype(&whisper_vad_free) release=nullptr;
    decltype(&whisper_vad_detect_speech) detect=nullptr;
    decltype(&whisper_vad_n_probs) count=nullptr;
    decltype(&whisper_vad_probs) probs=nullptr;
    ~Vad(){if(ctx)release(ctx);if(dll)FreeLibrary(dll);}
    template<class T>T api(const char* symbol){
        auto fn=GetProcAddress(dll,symbol);if(!fn)throw std::runtime_error("播放器的 VAD 引擎版本不兼容");
        return reinterpret_cast<T>(fn);
    }
    void open(const fs::path& player) {
        fs::path model,library;
        for(auto root:{player,env(L"APPDATA")/L"PotPlayerMini64"})
            for(auto folder:{root/L"Module/Whisper",root/L"Engine"}){
                if(model.empty() && fs::is_regular_file(folder/L"whisper.bin")) model=folder/L"whisper.bin";
                for(auto family:{L"CPU",L"Vulkan"}){
                    auto file=folder/family/L"whisper64.dll";
                    if(library.empty() && verified_whisper_dll(file))library=file;
                }
            }
        if(model.empty()||library.empty())throw std::runtime_error("需要播放器已适配的 Whisper 引擎和 VAD 模型");
        dll=LoadLibraryExW(library.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!dll)throw std::runtime_error("无法加载播放器的 VAD 引擎");
        release=api<decltype(release)>("whisper_vad_free");
        detect=api<decltype(detect)>("whisper_vad_detect_speech");
        count=api<decltype(count)>("whisper_vad_n_probs");probs=api<decltype(probs)>("whisper_vad_probs");
        auto params=api<decltype(&whisper_vad_default_context_params)>("whisper_vad_default_context_params")();
        params.n_threads=2;params.use_gpu=false;
        ctx=api<decltype(&whisper_vad_init_from_file_with_params)>("whisper_vad_init_from_file_with_params")(str(model).c_str(),params);
        if(!ctx)throw std::runtime_error("无法读取播放器的 VAD 模型");
    }
    std::vector<float> scan(const fs::path& wav,std::atomic_bool& stop,std::function<void(int)> progress) {
        const uint64_t frames=(wav_duration(wav)+31)/32;
        std::ifstream input(wav,std::ios::binary);input.seekg(44);
        std::vector<int16_t> pcm(512*1024);std::vector<float> samples(pcm.size()),speech;
        while(input && !stop){
            input.read((char*)pcm.data(),pcm.size()*2);int n=int(input.gcount()/2);
            if(!n)break;
            for(int i=0;i<n;++i)samples[i]=pcm[i]/32768.f;
            if(!detect(ctx,samples.data(),n))throw std::runtime_error("人声检测失败");
            int wanted=(n+511)/512,available=count(ctx);auto data=probs(ctx);
            if(!data || available<wanted)throw std::runtime_error("人声检测时间轴不完整");
            speech.insert(speech.end(),data,data+wanted);
            if(progress)progress((int)std::min<uint64_t>(100,speech.size()*100/std::max<uint64_t>(frames,1)));
        }
        if(stop)throw std::runtime_error("已取消");
        return speech;
    }
};

constexpr uint64_t sampleStartMs=180000, sampleEndMs=900000;
inline uint64_t sample_length(uint64_t duration) {
    const auto end=duration?std::min(duration,sampleEndMs):sampleEndMs;
    return end>sampleStartMs?end-sampleStartMs:0;
}
struct Uncertain : std::runtime_error {using std::runtime_error::runtime_error;};
constexpr int fineTuneRadiusMs=5000;

inline std::vector<Span> merged_cues(const Subtitle& sub){
    auto sorted=sub.cues;
    std::sort(sorted.begin(),sorted.end(),[](Span a,Span b){return a.start<b.start;});
    std::vector<Span> cues;
    for(auto s:sorted){
        if(s.start>=s.end)continue;
        if(cues.empty() || s.start>cues.back().end)cues.push_back(s);
        else cues.back().end=std::max(cues.back().end,s.end);
    }
    return cues;
}

struct SpeechWindow {
    int64_t start;
    int frames;
    std::vector<double> sum;
    double variance=0;
    SpeechWindow(uint64_t startMs,const std::vector<float>& speech)
        :start(startMs),frames(static_cast<int>(speech.size())),sum(frames+1){
        for(int i=0;i<frames;++i){
            sum[i+1]=sum[i]+speech[i];
            variance+=double(speech[i])*speech[i];
        }
        if(frames)variance-=sum.back()*sum.back()/frames;
    }
    double score(const std::vector<Span>& cues,int delay)const{
        if(!frames || variance<.002*frames)return -1;
        const int64_t left=start-delay;
        auto it=std::lower_bound(cues.begin(),cues.end(),left,[](Span c,int64_t x){return c.end<=x;});
        int active=0,count=0;
        double mass=0;
        for(;it!=cues.end() && it->start<left+int64_t(frames)*frameMs;++it){
            int a=std::max(0,int(std::llround((it->start-left)/double(frameMs))));
            int b=std::min(frames,int(std::llround((it->end-left)/double(frameMs))));
            if(a<b){active+=b-a;mass+=sum[b]-sum[a];++count;}
        }
        if(count<5 || active<=0 || active>=frames)return -1;
        return (mass-sum.back()*active/frames)/std::sqrt(variance*active*(1.-double(active)/frames));
    }
};

// Search absolute offsets within five seconds of the player's current offset.
// Include the exact baseline and endpoints, even when they are between VAD frames.
inline int estimate(const std::vector<float>& audio,const Subtitle& sub,std::atomic_bool& stop,
                    int baseOffset,uint64_t startMs=0){
    SpeechWindow window(startMs,audio);
    auto cues=merged_cues(sub);
    struct Candidate {int offset;double score;};
    std::vector<Candidate> candidates;
    auto add=[&](int correction){
        if(stop)throw std::runtime_error("已取消微调");
        int64_t offset=int64_t(baseOffset)+correction;
        if(offset<INT_MIN || offset>INT_MAX)return;
        candidates.push_back({int(offset),window.score(cues,int(offset))});
    };
    add(0);
    for(int delta=frameMs;delta<=fineTuneRadiusMs;delta+=frameMs){add(-delta);add(delta);}
    add(-fineTuneRadiusMs);add(fineTuneRadiusMs);
    auto best=candidates.front();
    for(auto c:candidates)if(c.score>best.score)best=c;
    double other=-1;
    for(auto c:candidates)
        if(std::abs(int64_t(c.offset)-best.offset)>=1500)other=std::max(other,c.score);
    if(best.score<.18 || best.score-other<.02)
        throw Uncertain("前后 5 秒内未找到清晰匹配，请先手动调近字幕");
    return best.offset;
}

inline int align_sampled(PotAudio& decoder,Vad& vad,const fs::path& media,const fs::path& wav,
        int track,const Subtitle& sub,int baseOffset,std::atomic_bool& stop,
        std::function<void(const std::wstring&)> status){
    const auto length=sample_length(decoder.duration_ms(media,stop));
    if(!length)throw Uncertain("影片时长不超过 3 分钟，没有可用于微调的片段");
    const auto end=sampleStartMs+length;
    wchar_t caption[40];
    swprintf_s(caption,L"取样 03:00–%02llu:%02llu",end/60000,end/1000%60);
    std::wstring range=caption;
    status(range+L"，正在读取音轨…");
    auto duration=decoder.extract(media,wav,track,stop,
        [&](int p){status(range+L"，读取音轨 "+std::to_wstring(p)+L"%");},length,true,sampleStartMs);
    if(stop)throw std::runtime_error("已取消微调");
    if(!duration)throw Uncertain("取样范围没有音频");
    auto speech=vad.scan(wav,stop,[&](int p){status(range+L"，检测对白 "+std::to_wstring(p)+L"%");});
    status(L"正在当前偏移前后 5 秒内微调…");
    return estimate(speech,sub,stop,baseOffset,sampleStartMs);
}
}

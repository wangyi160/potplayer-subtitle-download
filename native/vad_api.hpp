#pragma once
#include "core.hpp"
#include <regex>
#include <cstdint>

// Only the VAD ABI is declared here. No transcription API or recognition worker.
// Layout matches the bundled CPU engine; hashes pin the tested engine/model pair.
extern "C" {
struct whisper_vad_context;
struct whisper_vad_context_params { int n_threads; bool use_gpu; int gpu_device; };
whisper_vad_context_params whisper_vad_default_context_params(void);
whisper_vad_context* whisper_vad_init_from_file_with_params(const char*,whisper_vad_context_params);
bool whisper_vad_detect_speech(whisper_vad_context*,const float*,int);
int whisper_vad_n_probs(whisper_vad_context*);
float* whisper_vad_probs(whisper_vad_context*);
void whisper_vad_free(whisper_vad_context*);
}
namespace oc {
inline bool verified_vad_file(const fs::path& file,const char* expected) {
    return fs::is_regular_file(file) && hash_file(file)==expected;
}
constexpr const char* vadEngineSha="ffacf547e2be3a7b09761bba85af6536a2e2fa83e2a2e5a74b82e9fa3dcc264c";
constexpr const char* vadModelSha="2aa269b785eeb53a82983a20501ddf7c1d9c48e33ab63a41391ac6c9f7fb6987";
inline int64_t millis(const std::ssub_match& h,const std::ssub_match& m,const std::ssub_match& s,const std::ssub_match& ms) {
    return ((std::stoll(h)*60+std::stoll(m))*60+std::stoll(s))*1000+std::stoll(ms);
}
inline uint64_t wav_duration(const fs::path& p) {
    std::ifstream f(p,std::ios::binary);unsigned char h[44];f.read((char*)h,44);
    uint32_t rate=0,bytes=0;if(f.gcount()==44){memcpy(&rate,h+24,4);memcpy(&bytes,h+40,4);}
    if(f.gcount()!=44||memcmp(h,"RIFF",4)||memcmp(h+36,"data",4)||rate!=16000||h[22]!=1||h[34]!=16)
        throw std::runtime_error("音频缓存格式不符");
    return bytes/32;
}
}

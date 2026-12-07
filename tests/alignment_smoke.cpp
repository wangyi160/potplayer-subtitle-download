#include "../native/auto_sync.hpp"
#include <iostream>
using namespace oc;
int wmain(int argc,wchar_t** argv){
 try{
  if(argc!=4)throw std::runtime_error("Usage: alignment-smoke PLAYER_DIR AUDIO WORK_DIR");
  fs::path work=argv[3];fs::create_directories(work);
  std::atomic_bool stop{false};PotAudio decoder(argv[1]);
  auto wav=work/L"decoded.wav";auto duration=decoder.extract(argv[2],wav,0,stop);
  autosync::Vad vad;vad.open(argv[1]);auto speech=vad.scan(wav,stop,{});
  if(speech.empty()||!*std::max_element(speech.begin(),speech.end()))throw std::runtime_error("No VAD output");
  std::vector<autosync::Span> spans;
  for(size_t i=0;i<speech.size();){if(speech[i]<.5f){++i;continue;}size_t a=i;while(i<speech.size()&&speech[i]>=.5f)++i;if(i-a>=4)spans.push_back({int(a*32),int(i*32)});}
  auto timestamp=[](int ms){char b[40];snprintf(b,sizeof b,"%02d:%02d:%02d,%03d",ms/3600000,ms/60000%60,ms/1000%60,ms%1000);return std::string(b);};
  std::string srt;int n=0;
  for(auto span:spans){for(int a=span.start;a<span.end;a+=400){int b=std::min(a+400,span.end);srt+=std::to_string(++n)+"\n"+timestamp(a+2304)+" --> "+timestamp(b+2304)+"\nTest\n\n";}}
  auto file=work/L"offset.srt";write(file,srt);autosync::Subtitle sub(file);
  auto before=hash_file(file);int result=autosync::estimate(speech,sub,stop,-1000);
  if(std::abs(result+2304)>64||std::abs(result+1000)>5000)throw std::runtime_error("Known offset mismatch");
  bool rejected=false;try{autosync::estimate(std::vector<float>(speech.size(),0),sub,stop,-1000);}catch(const autosync::Uncertain&){rejected=true;}
  if(!rejected||hash_file(file)!=before)throw std::runtime_error("Uncertain result or source preservation failed");
  std::cout<<Json{{"ok",true},{"audio_ms",duration},{"vad_frames",speech.size()},{"known_offset_ms",-2304},{"found_offset_ms",result},{"silence_rejected",true},{"srt_unchanged",true}}.dump(2)<<std::endl;
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
}

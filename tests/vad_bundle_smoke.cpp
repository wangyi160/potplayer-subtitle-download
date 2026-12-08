#include "../native/auto_sync.hpp"
#include <iostream>
using namespace oc;
int wmain(int argc,wchar_t** argv){
 try {
  if(argc!=3)throw std::runtime_error("Usage: vad-bundle-smoke SPEECH_WAV WORK_DIR");
  auto bundle=self().parent_path();fs::path work=argv[2];
  std::atomic_bool stop{false};autosync::Vad vad;vad.open();
  wchar_t loaded[32768]{};
  if(!GetModuleFileNameW(vad.dll,loaded,32768) ||
     fs::canonical(loaded)!=fs::canonical(bundle/L"whisper64.dll"))
      throw std::runtime_error("VAD library was not loaded from the installed bundle");
  auto speech=vad.scan(argv[1],stop,{});
  if(speech.empty())throw std::runtime_error("No VAD output");
  for(float p:speech)if(!std::isfinite(p)||p<0||p>1)throw std::runtime_error("Invalid VAD probability");
  if(*std::max_element(speech.begin(),speech.end())<.5f ||
     *std::min_element(speech.begin(),speech.end())>.2f)
      throw std::runtime_error("Fixture must contain speech and pauses");

  // Corrupt/missing copies must be rejected even if the machine has PotPlayer VAD.
  for(auto name:{L"missing-engine",L"missing-model",L"bad-engine",L"bad-model"}){
   auto folder=work/name;fs::create_directories(folder);
   if(std::wstring(name)!=L"missing-engine")
       fs::copy_file(bundle/L"whisper64.dll",folder/L"whisper64.dll",fs::copy_options::overwrite_existing);
   if(std::wstring(name)!=L"missing-model")
       fs::copy_file(bundle/L"whisper.bin",folder/L"whisper.bin",fs::copy_options::overwrite_existing);
   if(std::wstring(name)==L"bad-engine")write(folder/L"whisper64.dll","corrupted engine");
   if(std::wstring(name)==L"bad-model")write(folder/L"whisper.bin","corrupted model");
   bool rejected=false;
   try{autosync::Vad broken;broken.open(folder);}catch(const std::runtime_error&){rejected=true;}
   if(!rejected)throw std::runtime_error("Missing/corrupt bundle silently accepted");
  }
  std::cout<<Json{{"ok",true},{"bundled_library",true},{"vad_frames",speech.size()},
    {"speech_and_silence_detected",true},{"missing_or_corrupt_rejected",4}}.dump(2)<<std::endl;
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
}

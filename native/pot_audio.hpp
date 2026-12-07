#pragma once
#include "core.hpp"
#include <cmath>
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
}
namespace oc {
// Declarations are build-time headers only. Every decoder function is resolved
// from the user's existing PotPlayer ffcodec64.dll; no FFmpeg binary is shipped.
class PotAudio {
 HMODULE dll=nullptr;
 template<class T>T get(const char* name){auto p=GetProcAddress(dll,name);if(!p)throw std::runtime_error(std::string("播放器音频接口缺失：")+name);return reinterpret_cast<T>(p);}
#define OC_API(name) decltype(&::name) name=nullptr
 OC_API(avformat_alloc_context);OC_API(avformat_open_input);OC_API(avformat_find_stream_info);OC_API(avformat_close_input);OC_API(avformat_free_context);
 OC_API(avcodec_find_decoder);OC_API(avcodec_alloc_context3);OC_API(avcodec_parameters_to_context);OC_API(avcodec_open2);OC_API(avcodec_send_packet);OC_API(avcodec_receive_frame);OC_API(avcodec_free_context);
 OC_API(av_packet_alloc);OC_API(av_packet_free);OC_API(av_packet_unref);OC_API(av_read_frame);OC_API(av_frame_alloc);OC_API(av_frame_free);OC_API(av_frame_unref);
 OC_API(swr_alloc_set_opts2);OC_API(swr_init);OC_API(swr_convert);OC_API(swr_get_out_samples);OC_API(swr_free);
#undef OC_API
 AVFormatContext* open_media(const fs::path& input,std::atomic_bool& cancel){
  auto format=avformat_alloc_context();
  if(!format)throw std::runtime_error("无法分配媒体读取器");
  format->interrupt_callback.callback=[](void* p){return static_cast<std::atomic_bool*>(p)->load()?1:0;};
  format->interrupt_callback.opaque=&cancel;
  if(avformat_open_input(&format,str(input).c_str(),nullptr,nullptr)<0 || avformat_find_stream_info(format,nullptr)<0){
   if(format)avformat_close_input(&format);
   throw std::runtime_error(cancel?"已取消":"PotPlayer 音频组件无法读取媒体");
  }
  return format;
 }
 public:
 explicit PotAudio(const fs::path& player){dll=LoadLibraryExW((player/L"ffcodec64.dll").c_str(),0,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);if(!dll)throw std::runtime_error("无法加载 PotPlayer 自带音频组件");
#define OC_LOAD(name) name=get<decltype(name)>(#name)
 OC_LOAD(avformat_alloc_context);OC_LOAD(avformat_open_input);OC_LOAD(avformat_find_stream_info);OC_LOAD(avformat_close_input);OC_LOAD(avformat_free_context);
 OC_LOAD(avcodec_find_decoder);OC_LOAD(avcodec_alloc_context3);OC_LOAD(avcodec_parameters_to_context);OC_LOAD(avcodec_open2);OC_LOAD(avcodec_send_packet);OC_LOAD(avcodec_receive_frame);OC_LOAD(avcodec_free_context);
 OC_LOAD(av_packet_alloc);OC_LOAD(av_packet_free);OC_LOAD(av_packet_unref);OC_LOAD(av_read_frame);OC_LOAD(av_frame_alloc);OC_LOAD(av_frame_free);OC_LOAD(av_frame_unref);
 OC_LOAD(swr_alloc_set_opts2);OC_LOAD(swr_init);OC_LOAD(swr_convert);OC_LOAD(swr_get_out_samples);OC_LOAD(swr_free);
#undef OC_LOAD
 auto probe=avformat_alloc_context();if(!probe)throw std::runtime_error("播放器音频组件初始化失败");int major=probe->av_class->version>>16;avformat_free_context(probe);if(major!=LIBAVUTIL_VERSION_MAJOR)throw std::runtime_error("此 PotPlayer 音频组件版本尚未适配（"+std::to_string(major)+"）");}
 ~PotAudio(){if(dll)FreeLibrary(dll);}
 uint64_t duration_ms(const fs::path& input,std::atomic_bool& cancel){
  auto format=open_media(input,cancel);
  auto duration=format->duration;
  avformat_close_input(&format);
  return duration>0?static_cast<uint64_t>(duration)/1000:0;
 }
 uint64_t extract(const fs::path& input,const fs::path& output,int audio_track,std::atomic_bool& cancel,std::function<void(int)> progress={},uint64_t limit_ms=0,bool presentation_time=false,uint64_t start_ms=0){
 AVFormatContext* format=nullptr;AVCodecContext* codec=nullptr;AVPacket* packet=nullptr;AVFrame* frame=nullptr;SwrContext* swr=nullptr;FILE* file=nullptr;uint64_t bytes=0;auto temp=output;temp+=L".part";fs::create_directories(output.parent_path());
 auto clean=[&]{if(file)fclose(file);if(swr)swr_free(&swr);if(frame)av_frame_free(&frame);if(packet)av_packet_free(&packet);if(codec)avcodec_free_context(&codec);if(format)avformat_close_input(&format);};
 try {
 format=open_media(input,cancel);
 int selected=-1,number=0;for(unsigned i=0;i<format->nb_streams;++i)if(format->streams[i]->codecpar->codec_type==AVMEDIA_TYPE_AUDIO){if(number++==audio_track){selected=(int)i;break;}}
 if(selected<0)throw std::runtime_error("媒体没有所选音轨");auto par=format->streams[selected]->codecpar;auto decoder=avcodec_find_decoder(par->codec_id);if(!decoder)throw std::runtime_error("PotPlayer 音频组件不支持此音轨");codec=avcodec_alloc_context3(decoder);if(!codec||avcodec_parameters_to_context(codec,par)<0||avcodec_open2(codec,decoder,0)<0)throw std::runtime_error("无法打开音频解码器");
 packet=av_packet_alloc();frame=av_frame_alloc();file=_wfopen(temp.c_str(),L"wb");if(!file)throw std::runtime_error("无法写入音频缓存");unsigned char header[44]={};fwrite(header,1,44,file);
 int64_t origin_us=format->start_time==AV_NOPTS_VALUE?0:format->start_time;
 if(start_ms){
  presentation_time=true;
  auto seek=get<decltype(&::av_seek_frame)>("av_seek_frame");
  if(seek(format,-1,origin_us+static_cast<int64_t>(start_ms)*1000,AVSEEK_FLAG_BACKWARD)<0)
   throw std::runtime_error("无法定位到用于对轴的音频片段");
 }
 int last=-1;uint64_t total=limit_ms?limit_ms*1000:(format->duration>0?(uint64_t)format->duration:0);std::vector<uint8_t> buffer;
 // The subtitle clock is relative to the container timeline. Account for stream
 // start offsets and discontinuities when extracting an alignment reference.
 auto place_frame=[&](uint8_t*& samples,int& count){
  if(!presentation_time)return;
  if(frame->best_effort_timestamp==AV_NOPTS_VALUE){
   if(start_ms && !bytes)throw std::runtime_error("音轨缺少片段定位时间戳");
   return;
  }
  auto tb=format->streams[selected]->time_base;
  double origin=origin_us/1000000.+start_ms/1000.;
  int64_t frame_sample=(int64_t)std::llround((frame->best_effort_timestamp*(double)tb.num/tb.den-origin)*16000);
  if(limit_ms)frame_sample=std::min<int64_t>(frame_sample,(int64_t)limit_ms*16);
  int64_t gap=frame_sample-(int64_t)(bytes/2);
  if((bytes || !start_ms) && std::abs(gap)<800)return; // Keep the sample boundary exact on seek.
  if(gap<0){int skip=(int)std::min<int64_t>(-gap,count);samples+=skip*2;count-=skip;return;}
  if(frame_sample>0x7ffffff0LL)throw std::runtime_error("音轨时间超出可分析范围");
  const uint8_t silence[8192]={};
  while(gap && !cancel){size_t block=(size_t)std::min<int64_t>(gap,sizeof(silence)/2);
   if(fwrite(silence,2,block,file)!=block)throw std::runtime_error("音频缓存写入失败");
   bytes+=block*2;gap-=block;
  }
 };
 auto receive=[&]{for(;;){int r=avcodec_receive_frame(codec,frame);if(r==AVERROR(EAGAIN)||r==AVERROR_EOF)break;if(r<0)throw std::runtime_error("音频解码失败");if(cancel)throw std::runtime_error("已取消");if(!swr){AVChannelLayout mono=AV_CHANNEL_LAYOUT_MONO;if(swr_alloc_set_opts2(&swr,&mono,AV_SAMPLE_FMT_S16,16000,&frame->ch_layout,(AVSampleFormat)frame->format,frame->sample_rate,0,0)<0||swr_init(swr)<0)throw std::runtime_error("播放器音频重采样失败");}int count=swr_get_out_samples(swr,frame->nb_samples);buffer.resize((size_t)std::max(1,count)*2);uint8_t* out=buffer.data();int got=swr_convert(swr,&out,count,(const uint8_t**)frame->extended_data,frame->nb_samples);if(got<0)throw std::runtime_error("音频转换失败");uint8_t* samples=buffer.data();place_frame(samples,got);if(limit_ms)got=(int)std::min<uint64_t>(got,(limit_ms*32>bytes?limit_ms*32-bytes:0)/2);if(fwrite(samples,2,got,file)!=(size_t)got)throw std::runtime_error("音频缓存写入失败");bytes+=got*2;int pc=total?(int)std::min<uint64_t>(99,bytes*100000000ULL/(32000*total)):0;if(pc!=last){last=pc;if(progress)progress(pc);}av_frame_unref(frame);}};
 int r=0;bool reachedEnd=false;
 while((r=av_read_frame(format,packet))>=0){
  if(cancel)throw std::runtime_error("已取消");
  if(presentation_time && limit_ms && packet->dts!=AV_NOPTS_VALUE){
   auto stream=format->streams[packet->stream_index];
   if(stream->codecpar->codec_type==AVMEDIA_TYPE_VIDEO || packet->stream_index==selected){
    double ms=packet->dts*(1000.*stream->time_base.num/stream->time_base.den)-origin_us/1000.;
    // Interleaved video can continue long after a short audio track has ended.
    if(ms>start_ms+limit_ms+3000){av_packet_unref(packet);reachedEnd=true;break;}
   }
  }
  if(packet->stream_index==selected){
   int sent=avcodec_send_packet(codec,packet);
   if(sent==AVERROR(EAGAIN)){receive();sent=avcodec_send_packet(codec,packet);}
   if(sent<0)throw std::runtime_error("音轨数据无效");
   receive();
  }
  av_packet_unref(packet);
  if(limit_ms && bytes>=limit_ms*32){reachedEnd=true;break;}
 }
 if(r!=AVERROR_EOF && !reachedEnd)throw std::runtime_error("音轨读取未完整结束");
 avcodec_send_packet(codec,nullptr);receive();
 if(swr){for(;;){buffer.resize(32768);uint8_t* out=buffer.data();int got=swr_convert(swr,&out,16384,nullptr,0);if(got<=0)break;if(limit_ms)got=(int)std::min<uint64_t>(got,(limit_ms*32>bytes?limit_ms*32-bytes:0)/2);if(fwrite(buffer.data(),2,got,file)!=(size_t)got)throw std::runtime_error("缓存写入失败");bytes+=got*2;}}
 if((!bytes && !(presentation_time && limit_ms))||bytes>0xffffffffULL-36)throw std::runtime_error("音轨为空或超出 WAV 范围");auto put=[&](int off,uint32_t v){memcpy(header+off,&v,4);};memcpy(header,"RIFF",4);put(4,(uint32_t)bytes+36);memcpy(header+8,"WAVEfmt ",8);put(16,16);header[20]=1;header[22]=1;put(24,16000);put(28,32000);header[32]=2;header[34]=16;memcpy(header+36,"data",4);put(40,(uint32_t)bytes);fseek(file,0,SEEK_SET);fwrite(header,1,44,file);if(fclose(file)!=0){file=nullptr;throw std::runtime_error("缓存保存失败");}file=nullptr;clean();if(!MoveFileExW(temp.c_str(),output.c_str(),MOVEFILE_REPLACE_EXISTING))throw std::runtime_error("音频缓存保存失败");if(progress)progress(100);return bytes/32;
 }catch(...){clean();throw;}
 }
};
}

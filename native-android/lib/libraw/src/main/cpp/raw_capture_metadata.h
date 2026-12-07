/* GPL-3.0-only. Bounded metadata-only open for capture-lens identification. */
#pragma once
#include "pread_datastream.h"
#include <array>
#include <optional>
#include <string>
namespace spectrafilm {
inline std::optional<std::array<std::string,8>> captureMetadataFd(int fd){
 struct stat st{};if(fd<0||::fstat(fd,&st)!=0||st.st_size<=0||st.st_size>64LL*1024*1024)return std::nullopt;
 PreadDatastream stream(fd);if(!stream.valid())return std::nullopt;
 LibRaw raw;raw.imgdata.rawparams.max_raw_memory_mb=64;
 if(raw.open_datastream(&stream)!=LIBRAW_SUCCESS)return std::nullopt;
 const auto& id=raw.imgdata.idata;const auto& lens=raw.imgdata.lens;
 auto bounded=[](const char* p,size_t size){return std::string(p,strnlen(p,size));};
 auto make=bounded(id.make,sizeof(id.make)),model=bounded(id.model,sizeof(id.model));
 const auto name=bounded(lens.Lens,sizeof(lens.Lens));
 const int flip=raw.imgdata.sizes.flip;const int orientations[]={1,2,4,3,5,8,6,7};
 const bool sensor=id.filters!=0||id.is_foveon!=0||id.colors==1;
 return std::array<std::string,8>{make.empty()?bounded(id.normalized_make,sizeof(id.normalized_make)):make,model.empty()?bounded(id.normalized_model,sizeof(id.normalized_model)):model,bounded(lens.LensMake,sizeof(lens.LensMake)),name.empty()?bounded(lens.makernotes.Lens,sizeof(lens.makernotes.Lens)):name,std::to_string(raw.imgdata.other.focal_len),std::to_string(raw.imgdata.other.aperture),std::to_string(flip>=0&&flip<8?orientations[flip]:1),sensor?"sensor":"processed"};
}
}

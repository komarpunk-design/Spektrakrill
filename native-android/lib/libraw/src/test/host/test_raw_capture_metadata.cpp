/* GPL-3.0-only. Metadata-only opens must not confuse LinearRaw with sensor RAW. */
#include "public_api_test_support.h"
#include "raw_capture_metadata.h"
#include <unistd.h>
#include <fcntl.h>
#include <cstdio>
#include <stdexcept>
struct File {
 int fd;
 explicit File(const std::vector<uint8_t>& bytes){char path[]="/tmp/sfraw-optics-XXXXXX";fd=mkstemp(path);if(fd<0)throw std::runtime_error("temp");unlink(path);if(write(fd,bytes.data(),bytes.size())!=ssize_t(bytes.size()))throw std::runtime_error("write");}
 ~File(){close(fd);}
};
int main()try{
 for(bool linear:{false,true}){
  sfraw::hosttest::PrecisionDngOptions o;o.linearRaw=linear;o.samplesPerPixel=linear?3:1;
  File file(sfraw::hosttest::makePrecisionUncompressedDng(o));lseek(file.fd,13,SEEK_SET);
  const auto meta=spectrafilm::captureMetadataFd(file.fd);
  if(!meta||(*meta)[7]!=(linear?"processed":"sensor")||lseek(file.fd,0,SEEK_CUR)!=13)throw std::runtime_error("RAW metadata routing or fd position");
 }
 if(spectrafilm::captureMetadataFd(-1))throw std::runtime_error("bad fd accepted");
 File oversized({});if(ftruncate(oversized.fd,64LL*1024*1024+1)!=0)throw std::runtime_error("truncate");if(spectrafilm::captureMetadataFd(oversized.fd))throw std::runtime_error("oversized metadata input accepted");
 int fds[2];if(pipe(fds)!=0)throw std::runtime_error("pipe");const auto pipeResult=spectrafilm::captureMetadataFd(fds[0]);close(fds[0]);close(fds[1]);if(pipeResult)throw std::runtime_error("pipe accepted");
 std::puts("PASS sensor/processed RAW metadata, shared fd offset, input bounds");return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}

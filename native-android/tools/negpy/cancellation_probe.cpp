// GPL-3.0-only. NegPy persistent Vulkan state survives every cancellation boundary.
#include "gpu/vulkan_compute.h"
#include "kernels/parallel.h"
#include "runtime/memory_budget.h"
#include <vector>
#include <iostream>
#include <stdexcept>
extern "C" int negpy_gpu_transform(const char*,const float*,int,int,double,double,int,float*,char*);
struct Poll{int calls=0,limit=0;};
static int cancel(void* data){auto& p=*static_cast<Poll*>(data);return ++p.calls==p.limit;}
int main()try {
    if(!spk::gpu::available())throw std::runtime_error("Actual Vulkan required");
    constexpr int n=8192;std::vector<float> input(n*3),reference(n*3),out(n*3);char info[1024];
    for(size_t i=0;i<input.size();++i)input[i]=-.3f+float(i%997)/600;
    auto render=[&](float* result){return negpy_gpu_transform("negpy-frontier",input.data(),n,1,.46,1,1,result,info);};
    if(render(reference.data()))throw std::runtime_error(info);
    Poll all;
    {spk::ParallelCancellationScope scope(cancel,&all);if(render(out.data()))throw std::runtime_error(info);}
    if(out!=reference)throw std::runtime_error("scope changed pixels");
    int interrupted=0;
    for(int limit=1;limit<=std::min(all.calls+4,32);++limit) {
        Poll request{0,limit};int status;
        {spk::ParallelCancellationScope scope(cancel,&request);status=render(out.data());}
        if(status)++interrupted;
        if(render(out.data())||out!=reference)throw std::runtime_error("cancel poisoned next Vulkan operation");
    }
    if(interrupted<1)throw std::runtime_error("cancellation boundary not exercised");
    if(!spk::gpu::release_resources())throw std::runtime_error("GPU resources not released");
    const auto snapshot=spk::memory::process_memory_budget().snapshot();
    if(snapshot.domains[size_t(spk::memory::MemoryDomain::GpuHost)].current_bytes||snapshot.domains[size_t(spk::memory::MemoryDomain::GpuDevice)].current_bytes)
        throw std::runtime_error("NegPy GPU buffers retained after release");
    if(render(out.data())||out!=reference)throw std::runtime_error("resource release poisoned the next operation");
    std::cout<<"PASS "<<interrupted<<" cancellation boundaries, resource release and exact recovery\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

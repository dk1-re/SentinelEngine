#include "console.hpp"
#include <fstream>
#include <algorithm>
#include <iomanip>

namespace front {
namespace {
using Pixels=std::vector<std::uint8_t>;
double error(const Pixels& a,const Pixels& b,int w,int h,bool lab) {
    if (a.size()!=b.size() || a.size()!=std::size_t(w)*h*4) throw std::runtime_error("frame size mismatch");
    auto width=lab?3*w/4:w;
    std::uint64_t delta{};
    for(int y=0;y<h;++y) for (int x=0;x<width;++x)
        for(int k=0;k<3;++k) {
            auto i=(std::size_t(y)*w+x)*4+k;
            delta+=std::abs(int(a[i])-int(b[i]));
        }
    return double(delta)/(width*h*3);
}
}
void Game::benchmark(const fs::path& output,int w,int h) {
    using Clock=std::chrono::steady_clock;
    const auto aspect=float(w)/float(h);
    std::ofstream file(output);
    file.exceptions(std::ios::badbit|std::ios::failbit);
    file<<"scenario,mode,width,height,tick,cpu_samples,build_median_us,build_p95_us,gpu_samples,gpu_median_ms,"
          "gpu_p95_ms,shadow_ms,scene_ms,post_ms,submitted,culled,lod0,lod1,lod2,poses,stream_bytes,triangles,draws,"
          "mean_rgb_delta\n"<<std::fixed<<std::setprecision(5);
    auto experiment=[&](const char* scene,const char* mode,bool gpu,bool cull,bool lod,const Pixels* ref) {
        const bool lab=page_==Page::range;
        stage_->gpu(gpu);
        options_.cull=cull;
        options_.lod=lod;
        const auto build=[&]() {
            if (lab) stage_->formation(field(),aspect,h,options_);
            else stage_->arena_view(battle(),aspect,false);
        };
        // CPU preparation is measured independently of driver queue pressure.
        sentinel::Samples<600> cpu;
        const int repeats=lab?60:600;
        for (int i=-repeats/10;i<repeats;++i) {
            const auto start=Clock::now();
            build();
            if (i>=0) cpu.push(std::chrono::duration<double,std::micro>(Clock::now()-start).count());
        }
        auto draw=[&](){stats_=graphics_.draw(stage_->frame(),*pipeline_,{},w,h);};
        (void)graphics_.timings(true);
        for (int i=0;i<8;++i) draw();
        (void)graphics_.timings(true);
        Meter samples;
        for (int batch=0;batch<6;++batch) {
            for (int j=0;j<8;++j) draw();
            for (auto row:graphics_.timings(true)) {
                samples.gpu.push(row.total());
                samples.shadow.push(row.milliseconds[0]);
                samples.main.push(row.milliseconds[1]);
                samples.post.push(row.milliseconds[2]);
            }
        }
        if (samples.gpu.size()!=48) throw std::runtime_error("incomplete GPU timings");
        auto pixels=graphics_.read_rgba();
        auto diff=ref?error(pixels,*ref,w,h,lab):0.;
        if (ref && diff>(cull?.025:.75)) throw std::runtime_error("visible frame differs in "+std::string(mode));
        const auto& m=stage_->census();
        file<<scene<<','<<mode<<','<<w<<','<<h<<','<<(lab?field().counters().step:battle().tick())<<','
            <<cpu.size()<<','<<cpu.summary().first<<','<<cpu.summary().second<<','<<samples.gpu.size()<<','
            <<samples.gpu.summary().first<<','<<samples.gpu.summary().second<<','<<samples.shadow.summary().first<<','
            <<samples.main.summary().first<<','<<samples.post.summary().first<<','<<m.visible<<','<<m.rejected<<','
            <<m.levels[0]<<','<<m.levels[1]<<','<<m.levels[2]<<','<<m.palettes<<','<<stats_.dynamic_bytes<<','
            <<stats_.indexed_triangles<<','<<stats_.calls<<',';
        if (ref) file<<diff;
        file<<'\n'<<std::flush;
        return pixels;
    };
    constexpr std::array steps{86u,507u,95u};
    constexpr std::array names{"dock","reactor","boss"};
    for (unsigned i=0;i<3;++i) {
        launch(i,true);
        advance(steps[i]);
        auto ref=experiment(names[i],"cpu",false,false,false,nullptr);
        experiment(names[i],"gpu",true,false,false,&ref);
    }
    range(128);
    advance(95);
    auto cpu=experiment("field128","cpu",false,false,false,nullptr);
    experiment("field128","gpu",true,false,false,&cpu);
    range(512);
    advance(155);
    options_.zoom=2.05f;
    auto full=experiment("field512","gpu",true,false,false,nullptr);
    experiment("field512","gpu-cull",true,true,false,&full);
    auto reduced=experiment("field512","gpu-lod",true,false,true,nullptr);
    experiment("field512","gpu-cull-lod",true,true,true,&reduced);
    range(4096);
    advance(155);
    experiment("field4096","gpu-cull-lod",true,true,true,nullptr);
    file.close();
}
} // namespace front

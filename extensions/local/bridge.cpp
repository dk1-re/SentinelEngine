// The host owns the buffers. A single worker uses each model session.
#include <llama.h>
#include <memory>
#include <cstring>
#include <vector>

namespace {
struct Session {
    llama_model* model{};
    llama_context* ctx{};
    ~Session() {
        if (ctx) llama_free(ctx);
        if (model) llama_model_free(model);
        llama_backend_free();
    }
};
}

extern "C" __declspec(dllexport) void* sentinel_open_v1(const char* file) noexcept {
    try {
        auto s=std::make_unique<Session>();
        llama_log_set([](ggml_log_level,const char*,void*) {},nullptr);
        llama_backend_init();
        auto mp=llama_model_default_params();
        mp.n_gpu_layers=0;
        s->model=llama_model_load_from_file(file,mp);
        if (!s->model) return nullptr;
        auto p=llama_context_default_params();
        p.n_ctx=1024;
        p.n_batch=1024;
        p.n_threads=p.n_threads_batch=4;
        s->ctx=llama_init_from_model(s->model,p);
        return s->ctx?s.release():nullptr;
    } catch (...) { return nullptr; }
}

extern "C" __declspec(dllexport) void sentinel_close_v1(void* session) noexcept {
    delete static_cast<Session*>(session);
}

extern "C" __declspec(dllexport) int sentinel_generate_v1(void* session,const char* prompt,
        const char* grammar,char* out,int capacity,bool (*cancel)(void*),void* state) noexcept {
    try {
        auto& s=*static_cast<Session*>(session);
        const auto* vocab=llama_model_get_vocab(s.model);
        std::vector<llama_token> input(928);
        const int n=llama_tokenize(vocab,prompt,static_cast<int>(std::strlen(prompt)),
                                   input.data(),static_cast<int>(input.size()),false,true);
        if (n<=0) return -1;
        llama_kv_self_clear(s.ctx);
        llama_set_abort_callback(s.ctx,cancel,state);
        struct Clear {
            llama_context* ctx;
            ~Clear(){ llama_set_abort_callback(ctx,nullptr,nullptr); }
        } clear{s.ctx};
        if (cancel(state) || llama_decode(s.ctx,llama_batch_get_one(input.data(),n))) return -2;
        using Sampler=std::unique_ptr<llama_sampler,decltype(&llama_sampler_free)>;
        Sampler chain(llama_sampler_chain_init(llama_sampler_chain_default_params()),llama_sampler_free);
        auto* g=llama_sampler_init_grammar(vocab,grammar,"root");
        if (!g) return -3;
        llama_sampler_chain_add(chain.get(),g);
        llama_sampler_chain_add(chain.get(),llama_sampler_init_greedy());
        int used=0;
        for(int i=0;i<96;++i) {
            if (cancel(state)) return -2;
            auto token=llama_sampler_sample(chain.get(),s.ctx,-1);
            if (llama_vocab_is_eog(vocab,token)) return used;
            const int size=llama_token_to_piece(vocab,token,out+used,capacity-used,0,false);
            if (size<=0 || size>capacity-used) return -4;
            used+=size;
            if (used>=capacity || llama_decode(s.ctx,llama_batch_get_one(&token,1))) return -5;
        }
        return -6;
    } catch (...) { return -7; }
}

#pragma once
// Optional, index-free parallel execution of checked one-shot scans.
// P always includes the calling thread. Inputs remain owned by the caller.
#include "one_shot.hpp"
#include <atomic>
#include <exception>
#include <thread>

namespace xnn::parallel {
using View = std::span<const Point>;
using Kernel = Hit (*)(const View&,Point);
inline Hit stripe(const View& p,Point q) {return stream::nearest(p,q);}
#ifdef XNN_STREAM8
inline Hit eight(const View& p,Point q) {
    return stream::impl::window<false,4,128,false,8>(p,q,nullptr);
}
#endif

namespace detail {
inline u32 checked(u32 p) {
    if(!p || p>64) throw std::invalid_argument("expected 1..64 total threads");
    return p;
}
struct alignas(64) Slot {
    Hit hit{};
    std::exception_ptr error{};
    std::atomic<u32> done{0};
};
struct Job {
    View pts;
    Point q;
    Kernel solve;
    u32 width;

    void check() const {
        stream::impl::input(pts,q);
        if(!solve) throw std::invalid_argument("null nearest-neighbor kernel");
    }
    // Shard i covers [floor(i*N/P),floor((i+1)*N/P)).
    u32 edge(u32 i) const {return u32(u64(i)*pts.size()/width);}
    void run(u32 i,Slot& out) const noexcept {
        try {
            const u32 begin=edge(i),end=edge(i+1);
            out.hit=solve(pts.subspan(begin,end-begin),q);
            if(out.hit.id!=none) out.hit.id+=begin;
            out.error=nullptr;
        } catch(...) {
            out.error=std::current_exception();
        }
    }
};
inline Hit reduce(const std::vector<Slot>& slots) {
    Hit result;
    for(const auto& s:slots) {
        if(s.error) std::rethrow_exception(s.error);
        result.offer(s.hit.d2,s.hit.id);
    }
    return result;
}
} // namespace detail

// Starts and joins P-1 new workers inside this call. No retained state.
inline Hit launch(View pts,Point q,u32 p,Kernel solve=stripe) {
    detail::Job job{pts,q,solve,detail::checked(p)};
    job.check();
    if(p==1) return solve(pts,q);
    std::vector<detail::Slot> slots(p);
    std::vector<std::jthread> threads;
    threads.reserve(p-1);
    for(u32 i=1;i<p;++i)
        threads.emplace_back([&,i]{job.run(i,slots[i]);});
    job.run(0,slots[0]);
    for(auto& t:threads) t.join();
    return detail::reduce(slots);
}

// One owner, one in-flight request. The pool does not retain an index or
// point values. A different span, query or checked kernel can be used on
// each call. Workers block on a generation word when the pool is idle.
class Pool {
    static constexpr u32 stop=UINT32_MAX;
    const u32 width;
    std::vector<detail::Slot> slots;
    std::vector<std::jthread> threads;
    alignas(64) std::atomic<u32> generation{0};
    std::atomic<u32> ready{0};
    alignas(64) detail::Job job{};

    void worker(u32 i) noexcept {
        u32 prev=0;
        ready.fetch_add(1,std::memory_order_release);
        ready.notify_one();
        for(;;) {
            generation.wait(prev,std::memory_order_acquire);
            const auto g=generation.load(std::memory_order_acquire);
            if(g==stop) return;
            job.run(i,slots[i]);
            prev=g;
            slots[i].done.store(g,std::memory_order_release);
            slots[i].done.notify_one();
        }
    }
    void finish() noexcept {
        generation.store(stop,std::memory_order_release);
        generation.notify_all();
        for(auto& t:threads) t.join();
    }

public:
    explicit Pool(u32 p):width(detail::checked(p)),slots(width) {
        threads.reserve(width-1);
        try {
            for(u32 i=1;i<width;++i)
                threads.emplace_back([this,i]{worker(i);});
        } catch(...) {
            finish();
            throw;
        }
        for(;;) {
            const auto r=ready.load(std::memory_order_acquire);
            if(r==width-1) break;
            ready.wait(r,std::memory_order_acquire);
        }
    }
    Pool(const Pool&)=delete;
    Pool& operator=(const Pool&)=delete;
    ~Pool() {finish();}

    Hit nearest(View pts,Point q,Kernel solve=stripe) {
        detail::Job next{pts,q,solve,width};
        next.check();
        if(width==1) return solve(pts,q);
        job=next;
        const auto prev=generation.load(std::memory_order_relaxed);
        // One request at a time: all workers acknowledged prev, so even
        // on wrap each worker sees a value distinct from its last one.
        const auto g=prev==stop-1 ? 1u : prev+1;
        generation.store(g,std::memory_order_release);
        generation.notify_all();
        job.run(0,slots[0]);
        for(u32 i=1;i<width;++i)
            slots[i].done.wait(prev,std::memory_order_acquire);
        job={}; // drop the caller's borrowed span before returning/throwing
        return detail::reduce(slots);
    }
};
} // namespace xnn::parallel

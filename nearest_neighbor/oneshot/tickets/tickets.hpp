#pragma once
#include "one_shot.hpp"
#include <atomic>
#include <exception>
#include <semaphore>
#include <thread>

namespace xnn::tickets {
using View=std::span<const Point>;
constexpr u32 tile=16384;
namespace impl {
// Carry the local incumbent across non-adjacent tiles. All IDs, including
// those tested by the SIMD tail, always refer to the original span.
struct Carry {
    void operator()(u32, View part, Point q, u32 base, Hit& best) const {
        using namespace stream::impl;
        u32 i=0, n=u32(part.size());
#if defined(__AVX2__) || defined(__AVX512F__)
        if(best.id==none)
            for(;i<std::min(n,32u);++i) offer(best,part[i],q,base+i);
        // Peel to an aligned XYZ group (12 is invertible in units of 4
        // modulo 16). Never read padding or any part of a neighbour's tile.
        while(i<n && (reinterpret_cast<std::uintptr_t>(part.data()+i)&63)) {
            offer(best,part[i],q,base+i);
            ++i;
        }
        if(i==n) return;
        Envelope env(q,floor_radius(best.d2));
        Validator check;
        for(;i+W<=n;i+=W) {
            const Raw block(part.data()+i);
            check.push(block);
            auto mask=env.survivors(block);
            if(!mask) continue;
            const auto old=best.d2;
            do {
                const auto j=i+u32(std::countr_zero(mask))/3;
                offer(best,part[j],q,base+j);
                mask&=mask-1;
            } while(mask);
            if(old!=best.d2) env=Envelope(q,floor_radius(best.d2));
        }
        check.check();
#endif
        for(;i<n;++i) offer(best,part[i],q,base+i);
    }
};
struct Request { virtual void run(u32 lane) noexcept=0; };
struct alignas(64) Slot {
    Hit hit;
    u32 count=0;
    std::exception_ptr error;
};
template<class Op,bool Fixed>
struct Pair final:Request {
    View sites;
    Point query;
    Op& eval;
    alignas(64) std::atomic<u32> cursor{0};
    Slot slots[2];
    Pair(View p,Point q,Op& op):sites(p),query(q),eval(op) {}
    void run(u32 lane) noexcept override {
        auto& s=slots[lane];
        const auto n=u32(sites.size());
        try {
            if constexpr(Fixed) {
                const u32 begin=lane?n/2:0, end=lane?n:n/2;
                eval(lane,sites.subspan(begin,end-begin),query,begin,s.hit);
                s.count=end-begin;
            } else {
                for(;;) {
                    // Only ownership, not result publication, uses cursor.
                    const auto begin=cursor.fetch_add(tile,std::memory_order_relaxed);
                    if(begin>=n) break;
                    const auto len=std::min(tile,n-begin);
                    eval(lane,sites.subspan(begin,len),query,begin,s.hit);
                    s.count+=len;
                }
            }
        } catch(...) {s.error=std::current_exception();}
    }
    Hit finish(std::array<u32,2>* counts) const {
        Hit best;
        for(const auto& s:slots) {
            if(s.error) std::rethrow_exception(s.error);
            best.offer(s.hit.d2,s.hit.id);
        }
        if(counts) *counts={slots[0].count,slots[1].count};
        return best;
    }
};
} // namespace impl

// One caller, at most one request in flight. An idle worker parks; no
// background indexing, retained data, polling, affinity changes or service.
class Pool {
    std::binary_semaphore ready{0}, start{0}, done{0};
    impl::Request* current=nullptr;
    std::jthread worker;
    void loop() noexcept {
        ready.release();
        for(;;) {
            start.acquire();
            if(!current) return;
            current->run(1);
            done.release();
        }
    }
public:
    Pool():worker([this]{loop();}) {ready.acquire();}
    Pool(const Pool&)=delete;
    Pool& operator=(const Pool&)=delete;
    ~Pool() {
        current=nullptr;
        start.release();
        worker.join();
    }
    void dispatch(impl::Request& job) {
        current=&job;
        start.release();
        job.run(0);
        done.acquire();
        current=nullptr;
    }
    Hit nearest(View,Point,std::array<u32,2>* counts=nullptr);
};

namespace impl {
template<bool Fixed=false,class Op>
Hit execute(Pool* pool,View p,Point q,Op&& op,std::array<u32,2>* counts=nullptr) {
    stream::impl::input(p,q);
    Pair<Op,Fixed> job(p,q,op);
    if(pool) pool->dispatch(job);
    else {
        std::jthread worker([&job]{job.run(1);});
        job.run(0);
        worker.join();
    }
    return job.finish(counts);
}
} // namespace impl
inline Hit launch(View p,Point q,std::array<u32,2>* counts=nullptr) {
    return impl::execute(nullptr,p,q,impl::Carry{},counts);
}
inline Hit Pool::nearest(View p,Point q,std::array<u32,2>* counts) {
    return impl::execute(this,p,q,impl::Carry{},counts);
}
} // namespace xnn::tickets

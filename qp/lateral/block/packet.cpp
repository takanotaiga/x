// Only the new route is timed here. Use the archived packet for all controls.
#include "block.hpp"
#include "../native/native_api.hpp"
#include <chrono>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace native {
std::unique_ptr<Method> make_dense(int);
static_assert(sizeof(Problem)==7750*sizeof(double) && std::is_trivially_copyable_v<Problem>);

// Columns: reserved raw time, wall ns, status, full stock fallback flag,
// number of compact face solves, failed sparse attempt flag.
extern "C" int block_packet(int count, const double* inputs, double* xy,
                            std::int64_t* stats, int timed) noexcept {
    if (count<1 || count>40) return -1;
    try {
        using Clock=std::chrono::steady_clock;
        using Hybrid=path_block::Workspace<N>;
        std::vector<Problem> data(count);
        std::memcpy(data.data(),inputs,count*sizeof(Problem));
        std::unique_ptr<Hybrid> path;
        for (int i=0; i<count; ++i) {
            auto& d=data[i];
            double* x=xy+i*(N+M);
            double* y=x+N;
            int status=0;
            auto start=timed ? Clock::now() : Clock::time_point{};
            path_block::Trace t;
            if (!path) path=std::make_unique<Hybrid>();
            bool fallback=!path->solve(d.p,d.q,d.l,d.u,x,y,t);
            if (i+1==count) path.reset();
            if (fallback) {
                auto stock=make_dense(0);
                stock->prepare(d,false,false);
                status=stock->solve(x,y);
            }
            if (timed) (void)Clock::now();             // same marker as archived packet
            if (fallback && !status && !reverse_path::check<N>(d.p,d.q,d.l,d.u,x,y))
                status=-100;
            auto finish=timed ? Clock::now() : Clock::time_point{};
            stats[6*i]=-1;
            stats[6*i+1]=std::chrono::duration_cast<std::chrono::nanoseconds>(finish-start).count();
            stats[6*i+2]=status;
            stats[6*i+3]=fallback;
            stats[6*i+4]=t.projections;
            stats[6*i+5]=t.sparse_miss;
        }
        return std::memcmp(data.data(),inputs,count*sizeof(Problem)) ? -2 : 0;
    } catch (...) { return -3; }
}
}

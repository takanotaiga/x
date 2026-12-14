// Dense-only changing-P reuse race. Links the original adapter objects.
#include "reverse.hpp"
#include "../native/native_api.hpp"
#include <chrono>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace native {
std::unique_ptr<Method> make_dense(int);
using Clock = std::chrono::steady_clock;
using Candidate = reverse_path::Workspace<N>;
static_assert(sizeof(Problem)==7750*sizeof(double) && std::is_trivially_copyable_v<Problem>);

// Per frame: raw ns (controls only), checked ns, status code, fallback flag.
extern "C" int reverse_packet(int method, int count, const double* inputs,
                              double* xy, std::int64_t* stats, int timed) noexcept {
    if (count<1 || count>40 || method<0 || method>11) return -1;
    try {
        std::vector<Problem> data(count);
        std::memcpy(data.data(),inputs,count*sizeof(Problem));
        std::unique_ptr<Method> solver;
        std::unique_ptr<Candidate> path;
        for (int i=0; i<count; ++i) {
            auto& d=data[i];
            double* x=xy+i*(N+M);
            double* y=x+N;
            int status=0;
            bool fallback=false;
            auto start=timed ? Clock::now() : Clock::time_point{};
            if (method==11) {
                if (!path) path=std::make_unique<Candidate>();
                fallback=!path->solve(d.p,d.q,d.l,d.u,x,y);
                if (i+1==count) path.reset();
            }
            auto raw=start;
            if (method!=11 || fallback) {
                if (!solver) solver=make_dense(fallback ? 0 : method);
                bool warm=!fallback && i>0;
                bool changed=warm && std::memcmp(d.p,data[i-1].p,sizeof(d.p));
                solver->prepare(d,changed,warm);
                status=solver->solve(x,y);
                if (fallback || i+1==count) solver.reset();
            }
            if (timed) raw=Clock::now();
            if (method!=11 || fallback) {
                if (!status && !reverse_path::check<N>(d.p,d.q,d.l,d.u,x,y)) status=-100;
            }
            auto finish=timed ? Clock::now() : Clock::time_point{};
            using ns=std::chrono::nanoseconds;
            stats[4*i]=method==11 ? -1 : std::chrono::duration_cast<ns>(raw-start).count();
            stats[4*i+1]=std::chrono::duration_cast<ns>(finish-start).count();
            stats[4*i+2]=status;
            stats[4*i+3]=fallback;
        }
        return std::memcmp(data.data(),inputs,count*sizeof(Problem)) ? -2 : 0;
    } catch (...) { return -3; }
}
}

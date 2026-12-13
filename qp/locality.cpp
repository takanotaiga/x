// Structured non-local test and memory accounting for the public xqp API.
#include "qp.hpp"
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

using namespace xqp;
using Clock = std::chrono::steady_clock;

static void require(bool ok) {
    if (!ok) throw std::runtime_error("non-local factor check failed");
}
static double median(Vec times) {
    std::sort(times.begin(),times.end());
    return times[times.size()/2];
}
static size_t peak_kib() {
    std::ifstream f("/proc/self/status");
    std::string line;
    while (std::getline(f,line))
        if (line.starts_with("VmHWM:")) return std::stoull(line.substr(6));
    return 0; // Linux-only optional whole-process peak
}
static void verify(const Result& s, double t, int factors) {
    require(s.status == Status::solved && s.factorizations == factors);
    for (double x : s.x) require(std::abs(x-t) < 1e-9);
    for (double y : s.y) require(std::abs(y+1.5*t) < 1e-9);
}
int main(int argc, char** argv) {
    const int n = argc > 1 ? std::stoi(argv[1]) : 4096;
    require(n >= 2 && n <= 1000000 && n%2 == 0);
    int m = n/2;
    Csr h,a;
    for (int i = 0; i < n; ++i) {
        if (i >= m) { h.col.push_back(i-m); h.val.push_back(-.5); }
        h.col.push_back(i); h.val.push_back(2.);
        h.ptr.push_back(static_cast<int>(h.col.size()));
        if (i < m) {
            a.col.insert(a.col.end(),{i,i+m});
            a.val.insert(a.val.end(),{1.,1.});
            a.ptr.push_back(static_cast<int>(a.col.size()));
        }
    }
    Vec q(n), b1(m,2.), b2(m,4.);
    Options opt;
    opt.max_profile = 4*n;
    Vec setup,cold,warm;
    for (int i = -1; i < 15; ++i) {
        auto t0 = Clock::now();
        Solver solver(h,a,opt);
        auto t1 = Clock::now();
        auto first = solver.solve(q,b1,b1);
        auto t2 = Clock::now();
        auto second = solver.solve(q,b2,b2);
        auto t3 = Clock::now();
        verify(first,1.,0);
        verify(second,2.,0);
        if (i >= 0) {
            setup.push_back(std::chrono::duration<double,std::micro>(t1-t0).count());
            cold.push_back(std::chrono::duration<double,std::micro>(t2-t0).count());
            warm.push_back(std::chrono::duration<double,std::micro>(t3-t2).count());
        }
    }
    const auto peak = peak_kib(); // before the independent factor inspection
    detail::Profile f;
    require(f.build(h,a,Ids(m,2),0.,Vec(m),opt.max_profile) && f.compressed);
    const auto& c = f.compact;
    std::uint64_t envelope = 0;
    for (size_t j=0; j<f.first.size(); ++j) envelope += j-f.first[j]+1;
    const auto stored = c.inv.size()+c.val.size();
    require(stored == size_t(3*n));
    // All profile vector capacities, including scratch and integer metadata.
    const auto bytes = sizeof(f)+sizeof(double)*(c.val.capacity()+c.inv.capacity()+
        f.data.capacity()+f.scratch.capacity()) + sizeof(size_t)*f.off.capacity() +
        sizeof(int)*(f.xmap.capacity()+f.ymap.capacity()+f.first.capacity()+
        c.source.capacity()+c.ptr.capacity()+c.reach.capacity()+c.start.capacity()+
        c.rows.capacity()+c.end.capacity());
    std::cout << n << ',' << m << ',' << envelope << ',' << stored << ',' << bytes << ','
              << peak << ',' << median(setup) << ',' << median(cold) << ',' << median(warm) << '\n';
}

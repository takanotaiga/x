// Test bridge: reads only original data and tau, never reference solutions.
#include "curvature.hpp"
#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>

namespace {
using namespace xqp;

Vec read(int count) {
    Vec v(count);
    for (double& z : v) {
        std::string token;
        if (!(std::cin >> token)) throw std::runtime_error("truncated test data");
        size_t end;
        z = std::stod(token,&end);
        if (end != token.size()) throw std::runtime_error("bad number");
    }
    return v;
}

Csr matrix(int n, int m, bool lower) {
    Csr a;
    for (int i = 0; i < m; ++i) {
        auto r = read(n);
        for (int j = 0; j < (lower ? i+1 : n); ++j) if (r[j]) {
            a.col.push_back(j);
            a.val.push_back(r[j]);
        }
        a.ptr.push_back(int(a.col.size()));
    }
    return a;
}

using namespace xqp::curvature;
void timing(const Csr& p, const Csr& a, const Vec& q,
            const Vec& l, const Vec& u, double tau, const Report& r) {
    if (r.decision != Decision::certified) throw std::runtime_error("uncertified timing case");
    constexpr int reps = 8, trials = 15;
    Prepared cached(p);
    auto measure = [&](int which) {
        int count = 0;
        auto start = std::chrono::steady_clock::now();
        for (int j = 0; j < reps; ++j) {
            if (which == 0) count += Prepared(p).valid();
            if (which == 1) count += Prepared(p).check(a,q,l,u,r.x,r.y,tau)==Decision::certified;
            if (which == 2) count += cached.check(a,q,l,u,r.x,r.y,tau)==Decision::certified;
        }
        auto end = std::chrono::steady_clock::now();
        if (count != reps) throw std::runtime_error("timing gate failed");
        return std::chrono::duration<double,std::micro>(end-start).count()/reps;
    };
    for (int mode=0; mode<3; ++mode) (void)measure(mode);
    for (int trial = 0; trial < trials; ++trial) {
        std::array<double,3> t{};
        for (int j = 0; j < 3; ++j) {
            int k = (j+trial)%3;
            t[k] = measure(k);
        }
        std::cout << p.rows() << ' ' << trial << ' ' << t[0] << ' ' << t[1] << ' ' << t[2] << '\n';
    }
}
void one(int n, int m, bool bench) {
    if (n < 1 || m < 0 || n > 100 || m > 256) throw std::runtime_error("bad size");
    double tau = read(1)[0];
    auto p = matrix(n,n,true), a = matrix(n,m,false);
    auto q = read(n), l = read(m), u = read(m);
    auto r = solve(p,a,q,l,u,tau);
    if (bench) return timing(p,a,q,l,u,tau,r);
    std::cout << int(r.decision);
    if (r.decision == Decision::certified) {
        if (!verify_factor(p,r.proof)) throw std::runtime_error("bad factor");
        std::cout << ' ' << r.proof.delta << ' ' << r.proof.factor.size();
        for (int z : r.proof.factor) std::cout << ' ' << z;
        for (double z : r.x) std::cout << ' ' << z;
        for (double z : r.y) std::cout << ' ' << z;
    } else if (!r.x.empty() || !r.y.empty()) throw std::runtime_error("decline with point");
    std::cout << '\n';
}
}
int main(int argc, char** argv) {
    bool bench = argc==2 && std::string(argv[1])=="--timing";
    std::cout << std::setprecision(17);
    int n, m;
    while (std::cin >> n) {
        if (!(std::cin >> m)) throw std::runtime_error("missing sizes");
        one(n,m,bench);
    }
    if (!std::cin.eof()) throw std::runtime_error("bad test stream");
}

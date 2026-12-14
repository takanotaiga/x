// Test bridge: reads only original data and tau, never reference solutions.
#include "face.hpp"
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

void emit(const std::vector<face::Scalar>& v) {
    for (const auto& t : v)
        std::cout << ' ' << t.numerator << ' ' << t.denominator << ' ' << t.exponent;
}

void one(int n, int m) {
    if (n < 1 || m < 0 || n > 100 || m > 256) throw std::runtime_error("bad size");
    double tau = read(1)[0];
    auto p = matrix(n,n,true), a = matrix(n,m,false);
    auto q = read(n), l = read(m), u = read(m);
    auto r = face::solve({},p,a,q,l,u,tau);
    const auto& b = r.base;
    std::cout << int(b.decision) << ' ' << int(b.reason) << ' ' << r.attempts
              << ' ' << int(bool(r.rescue));
    if (r.rescue) {
        if (!face::verify({},p,a,q,l,u,*r.rescue)) throw std::runtime_error("bad witness");
        emit(r.rescue->x);
        emit(r.rescue->y);
    } else if (b.decision == objective::Decision::separating_ray ||
               b.decision == objective::Decision::recession_ray) {
        for (double z : b.stock->certificate) std::cout << ' ' << z;
    } else {
        for (double z : b.x) std::cout << ' ' << z;
    }
    std::cout << '\n';
}
}

int main() {
    std::cout << std::setprecision(17);
    int n, m;
    while (std::cin >> n) {
        if (!(std::cin >> m)) throw std::runtime_error("missing sizes");
        one(n,m);
    }
    if (!std::cin.eof()) throw std::runtime_error("bad test stream");
}

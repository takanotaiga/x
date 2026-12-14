// Frozen MAT cohort only. Audit checks PSD before dispatch. The objective
// constant and table value stay outside this executable.
#include "../certified-curvature/curvature.hpp"
#include "../certified-face/face.hpp"
#include <iomanip>
#include <iostream>
#include <string>

namespace {
using namespace xqp;

int count(int limit) {
    int x;
    if (!(std::cin >> x) || x<0 || x>limit) throw std::runtime_error("bad count");
    return x;
}

Vec read(int n) {
    Vec v(n);
    for (auto& x:v) {
        std::string token;
        if (!(std::cin >> token)) throw std::runtime_error("truncated input");
        size_t end;
        x=std::stod(token,&end);
        if (end!=token.size()) throw std::runtime_error("bad number");
    }
    return v;
}

Csr csr(int m, int n, bool lower) {
    Csr a;
    for (int i=0; i<m; ++i) {
        int k=count(n);
        for (int j=0; j<k; ++j) a.col.push_back(count(n-1));
        auto v=read(k);
        a.val.insert(a.val.end(),v.begin(),v.end());
        a.ptr.push_back(int(a.val.size()));
    }
    a.validate(n,lower);
    return a;
}

void print(const Vec& x) {
    for (double v:x) std::cout << ' ' << v;
}
void print(const std::vector<face::Scalar>& x) {
    for (const auto& v:x)
        std::cout << ' ' << v.numerator << ' ' << v.denominator << ' ' << v.exponent;
}
}

int main() {
    using namespace xqp;
    int n=count(96), m=count(2048);
    if (!n) throw std::runtime_error("empty model");
    auto p=csr(n,n,true), a=csr(m,n,false);
    auto q=read(n), l=read(m), u=read(m);
    std::string extra;
    if (std::cin >> extra) throw std::runtime_error("trailing input");
    std::cout << std::setprecision(17);
    auto r=Solver(p,a).solve(q,l,u);
    std::cout << "stock " << int(r.status);
    if (r.status==Status::solved) { print(r.x); print(r.y); }
    std::cout << '\n';
    // Face calls objective::solve internally. Do not rerun that stage.
    constexpr double tau=1.e-7;
    const bool eligible=n<=64 && m<=192;
    face::Report f;
    if (eligible) f=face::solve({},p,a,q,l,u,tau);
    else f.base=objective::solve({},p,a,q,l,u,tau);
    const auto& b=f.base;
    std::cout << "box " << int(b.decision) << ' ' << int(b.reason);
    if (!b.x.empty()) {
        print(b.x);
        if (b.stock) print(b.stock->y);
        else print(Vec(m));
    }
    std::cout << '\n';
    if (eligible) {
        std::cout << "face " << f.attempts << ' ' << int(bool(f.rescue));
        if (f.rescue) {
            if (!face::verify({},p,a,q,l,u,*f.rescue)) throw std::runtime_error("face witness");
            print(f.rescue->x); print(f.rescue->y);
        }
        std::cout << '\n';
    }
    if (n<=64) {
        auto z=curvature::solve(p,a,q,l,u,tau);
        std::cout << "curvature " << int(z.decision);
        if (z.decision==curvature::Decision::certified) {
            if (!curvature::verify_factor(p,z.proof)) throw std::runtime_error("invalid factor");
            print(z.x); print(z.y);
        }
        std::cout << '\n';
    }
}

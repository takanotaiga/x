// Private test stream: CSR matrices and q,l,u only. Responses stay local.
#include "wide.hpp"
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

void print(const wide::Words& w) {
    if (w.empty()) std::cout << '0';
    for (auto it=w.rbegin(); it!=w.rend(); ++it)
        std::cout << std::hex << std::setw(8) << std::setfill('0') << *it;
}
void print(const std::vector<wide::Integer>& v) {
    for (const auto& x:v) {
        std::cout << (x.negative ? " -" : " ");
        print(x.limb);
    }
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
    auto r=wide::solve({},p,a,q,l,u);
    auto& t=r.trace;
    std::cout << (r.stock ? int(*r.stock) : -1);
    for (int v:{t.sets,t.images,t.bad_pivots,t.swaps,t.checked,t.oversized,
                t.singular,t.wrong_face,t.capped,t.overflow,t.winning_mode})
        std::cout << ' ' << v;
    if (r.witness) {
        const auto& w=*r.witness;
        if (!wide::verify({},p,a,q,l,u,w)) throw std::runtime_error("invalid proof");
        std::cout << ' ';
        print(w.denominator);
        print(w.x); print(w.y);
    }
    std::cout << '\n';
}

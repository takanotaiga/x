// Audit only: read compact signed incidence rows so long cycles stay sparse.
#include "qp.hpp"
#include <iomanip>
#include <iostream>
#include <string>

int main() {
    using namespace xqp;
    int n,m;
    size_t budget;
    if (!(std::cin>>n>>m>>budget) || n<=0 || m<0 || n>1000000 || m>2000000) return 1;
    Vec q(n),l(m),u(m);
    Csr p,a;
    for (int i=0;i<n;++i) {
        if (!(std::cin>>q[i])) return 1;
        p.col.push_back(i); p.val.push_back(1.); p.ptr.push_back(i+1);
    }
    for (int r=0;r<m;++r) {
        int i,j;
        double c;
        std::string lo,hi;
        if (!(std::cin>>i>>j>>c>>lo>>hi) || i<0 || i>n || j<0 || j>n || i==j) return 1;
        if (i>j) { std::swap(i,j); c = -c; }
        a.col.push_back(i); a.val.push_back(c);
        if (j<n) { a.col.push_back(j); a.val.push_back(-c); }
        a.ptr.push_back(int(a.col.size()));
        l[r] = std::stod(lo);
        u[r] = std::stod(hi);
    }
    Options opt;
    opt.max_profile = budget;
    auto r = Solver(std::move(p),std::move(a),opt).solve(q,l,u);
    std::cout << static_cast<int>(r.status) << std::setprecision(17);
    if (r.status==Status::solved) {
        for (double x : r.x) std::cout << ' ' << x;
        for (double y : r.y) std::cout << ' ' << y;
    } else for (double z : r.certificate) std::cout << ' ' << z;
    std::cout << '\n';
}

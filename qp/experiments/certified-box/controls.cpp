// Generated development controls. The seeds were drawn after objective.hpp
// was frozen; these are not blind, production, or performance measurements.
#include "objective.hpp"
#include <array>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>

namespace {
using namespace xqp;
using namespace xqp::objective;
using Rows = std::vector<Vec>;
enum Family { tree, flat, shifted, interior, mixed, rational, uncovered, conflict,
              descent, cut, count };
const std::array names{"tree","flat","shifted","interior","mixed","rational",
                       "uncovered","conflict","descent","cut"};
void require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}
struct Random {
    std::mt19937_64 g;
    int pick(int n) { return int(g()%n); }
    int sign() { return pick(2)?1:-1; }
    double power(int low,int high) { return std::ldexp(1.,low+pick(high-low+1)); }
};

Csr csr(const Rows& rows, bool lower=false) {
    Csr out;
    for (int i=0;i<int(rows.size());++i) {
        int end=lower?i+1:int(rows[i].size());
        for (int j=0;j<end;++j) if (rows[i][j]) {
            out.col.push_back(j); out.val.push_back(rows[i][j]);
        }
        out.ptr.push_back(int(out.col.size()));
    }
    return out;
}
struct Problem {
    int n;
    Rows p,a;
    Vec q,l,u,x,y;
    explicit Problem(int dim):n(dim),p(n,Vec(n)),q(n),x(n){}
    Vec unit(int j,double v) const { Vec r(n); r[j]=v; return r; }
    void row(Vec r,double low,double high,double dual=0) {
        a.push_back(std::move(r)); l.push_back(low); u.push_back(high); y.push_back(dual);
    }
    void box(Random& gen,int j,double low,double high,double force) {
        double v=gen.sign()*gen.power(-5,5);
        double left=v*low,right=v*high,t=force/v;
        if (v<0) std::swap(left,right);
        if (gen.pick(2)) row(unit(j,v),left,right,t);
        else {
            row(unit(j,v),left,inf,std::min(t,0.));
            row(unit(j,v),-inf,right,std::max(t,0.));
        }
        if (!gen.pick(3)) row(unit(j,-2*v),-2*right-1,-2*left+1);
    }
    void plant() {
        for (int j=0;j<n;++j) {
            for (int k=0;k<n;++k) q[j]-=p[j][k]*x[k];
            for (size_t i=0;i<a.size();++i) q[j]-=a[i][j]*y[i];
        }
    }
    void rank_one(const Vec& v,double weight) {
        for (int j=0;j<n;++j)
            for (int k=0;k<n;++k) p[j][k]+=weight*v[j]*v[k];
    }
    void graph(Random& gen,Family family) {
        int active=family==flat?n-2:n;
        Vec d(n);
        Ids order(active); std::iota(order.begin(),order.end(),0);
        for (auto& v:d) v=gen.sign()*gen.power(-9,9);
        for (int j=active-1;j>0;--j) std::swap(order[j],order[gen.pick(j+1)]);
        for (int j=1;j<active;++j) {
            int i=order[j], k=order[gen.pick(j)];
            Vec edge=unit(i,d[i]); edge[k]=-d[k];
            rank_one(edge,gen.power(-2,3));
        }
        // P=sum w*(d_i e_i-d_j e_j)*(...)'. All active d_i*x_i attain
        // the same value. A sparse tilt pins it, or a mixed row cuts it.
        double h=gen.power(9,19), tilt=gen.power(-43,-32);
        int anchor=gen.pick(active);
        for (int j=0;j<n;++j) {
            double b=h/std::abs(d[j]);
            x[j]=j<active ? (family==cut?h/4:h)/d[j] : 0.;
            box(gen,j,-b,b,(family!=cut && j==anchor)?tilt*d[j]:0.);
        }
        if (family==cut) row(d,-inf,n*h/4,tilt);
        plant();
    }
    void dense(Random& gen,Family family) {
        Vec v(n);
        for (auto& z:v) z=gen.sign()*(1+gen.pick(3));
        rank_one(v,1.);
        for (int j=0;j<n;++j) p[j][j]+=1+gen.pick(7);
        double h=gen.power(13,32);
        for (int j=0;j<n;++j) {
            if (family==shifted) {
                int s=gen.sign();
                x[j]=s*(3+gen.pick(6))*h;
                box(gen,j,x[j]-(s>0?2*h:0.),x[j]+(s<0?2*h:0.),s*512*n*h);
            } else {
                x[j]=gen.sign()*(1+gen.pick(4))*.25;
                box(gen,j,-3.,3.,0.);
            }
        }
        if (family!=interior) {
            for (int i=0;i<4;++i) {
                Vec r(n);
                for (auto& z:r) z=gen.sign()*(1+gen.pick(3));
                double b=std::inner_product(r.begin(),r.end(),x.begin(),0.);
                double t=family==mixed?gen.power(-2,2):0;
                if (i==0) row(r,b,b,gen.sign()*t);
                if (i==1) row(r,b,inf,-t);
                if (i==2) row(r,-inf,b,t);
                if (i==3) row(r,b-1,b+2);
            }
        }
        plant();
    }
    void make(Random& gen,Family family) {
        if (family==tree || family==flat || family==cut) return graph(gen,family);
        if (family==shifted || family==interior || family==mixed) return dense(gen,family);
        for (int j=0;j<n;++j) {
            if (family==rational) {
                // The exact optimizer is b/v, b in {1,2}, v signed odd >1
                // in magnitude. A binary64 point can never attain it.
                int s=gen.sign(), v=gen.sign()*(3+2*gen.pick(7));
                q[j]=s*v;
                row(unit(j,v),1.,2.,-s);
            } else if (family==descent && j==n-1) {
                q[j]=-gen.power(-10,8); row(unit(j,1),-1.,inf);
            } else {
                p[j][j]=gen.power(-3,3);
                row(unit(j,1),-1.,family==uncovered?inf:1.);
            }
        }
        if (family==conflict) row(unit(gen.pick(n),1),2.,inf);
    }
    long double objective(const Vec& z) const {
        long double f=0;
        for (int j=0;j<n;++j) {
            f+=static_cast<long double>(q[j])*z[j];
            for (int k=0;k<n;++k) f+=.5L*p[j][k]*z[j]*z[k];
        }
        return f;
    }
    // Optional machine-readable record for an independent exact audit.
    void emit(Family f,const Outcome& o,double tol) const {
        auto vec=[](const Vec& v){for(double z:v) std::cout<<' '<<z;};
        std::cout<<std::setprecision(17)<<names[f]<<' '<<n<<' '<<a.size()<<' '
                 <<int(o.decision)<<' '<<int(o.reason)<<' '<<tol;
        for (auto& r:p) vec(r);
        for (auto& r:a) vec(r);
        vec(q);vec(l);vec(u);vec(x);vec(y);vec(o.x);
        if (o.stock) vec(o.stock->certificate);
        std::cout<<'\n';
    }
};
struct Stats {
    int pre=0,raw=0,projected=0,ray=0,declined=0,over=0,infeasible=0;
    void record(const Outcome& o) {
        switch(o.decision) {
            case Decision::corner_exact: ++pre; break;
            case Decision::stock_exact: case Decision::stock_bounded: ++raw; break;
            case Decision::projected_exact: case Decision::projected_bounded: ++projected;break;
            case Decision::separating_ray: case Decision::recession_ray: ++ray;break;
            case Decision::uncertified: ++declined;break;
        }
        over+=o.reason==Reason::above_budget;
        infeasible+=o.reason==Reason::infeasible_point;
    }
};
void exercise(Random& gen,Family family,Stats& stats,bool emit,bool audit_mixed) {
    Problem b(5+gen.pick(7));
    b.make(gen,family);
    auto p=csr(b.p,true),a=csr(b.a);
    constexpr double tol=1e-7;
    auto o=solve({},p,a,b.q,b.l,b.u,tol);
    stats.record(o);
    if (emit) b.emit(family,o,tol);
    if (audit_mixed && family==mixed) {
        require(o.stock && o.stock->status==Status::solved &&
                o.stock->x.size()==size_t(b.n) && o.stock->y.size()==b.a.size(),
                "missing stock primal and dual for audit");
        auto vector=[](const Vec& v){for(double z:v) std::cout<<' '<<z;};
        std::cout<<std::setprecision(17)<<b.n<<' '<<b.a.size()<<' '
                 <<int(o.decision)<<' '<<int(o.reason)<<' '<<tol;
        for (const auto& r:b.p) vector(r);
        for (const auto& r:b.a) vector(r);
        vector(b.q); vector(b.l); vector(b.u); vector(b.x); vector(b.y);
        vector(o.stock->x); vector(o.stock->y); std::cout<<'\n';
    }
    if (family==conflict || family==descent) {
        require(o.stock && o.x.empty() && o.decision==(family==conflict?
                Decision::separating_ray:Decision::recession_ray),"missing verified ray");
        auto invalid=*o.stock;
        for (double& z:invalid.certificate) z=-z;
        require(inspect({},p,a,b.q,b.l,b.u,invalid).reason==Reason::invalid_witness,"wrong ray");
        return;
    }
    if (family==uncovered) {
        require(o.decision==Decision::uncertified && o.x.empty() && o.reason==Reason::no_cover,
                "uncovered solved point");
        return;
    }
    if (family!=rational) {
        Result known;
        known.status=Status::solved; known.x=b.x; known.y=b.y;
        auto w=inspect({},p,a,b.q,b.l,b.u,known,0);
        require(w.decision==Decision::stock_exact,"planted KKT identity");
    } else {
        require(solve({},p,a,b.q,b.l,b.u,0).decision==Decision::uncertified,
                "nonrepresentable rational exact optimum");
    }
    if (family==tree || family==flat || family==shifted)
        require(o.decision==Decision::corner_exact && !o.stock && o.x==b.x,
                "planted signed corner");
    if (o.decision==Decision::uncertified) {
        require(o.x.empty(),"declined with trusted point");
        return;
    }
    require(o.x.size()==size_t(b.n),"non-primal decision for feasible bounded input");
    // Coarse, independent gross-error check; --emit enables a rational audit.
    long double optimum=b.objective(b.x);
    if (family==rational) {
        optimum=0;
        for (auto z:b.y) optimum+=z<0?1:-2;
    }
    long double error=std::abs(b.objective(o.x)-optimum)/(1+std::abs(optimum));
    require(error<=tol,"gross normalized objective mismatch");
}
}
int main(int argc,char** argv) {
    bool emit=argc==2 && std::string(argv[1])=="--emit";
    bool audit_mixed=argc==2 && std::string(argv[1])=="--audit-mixed";
    std::array<Stats,count> stats{};
    for (auto seed:{0xf423eba87b8708beULL,0x4b65ee20434aa2caULL}) {
        Random gen{std::mt19937_64(seed)};
        for (int i=0;i<count;++i)
            for (int k=0;k<24;++k) exercise(gen,Family(i),stats[i],emit,audit_mixed);
    }
    if (!emit && !audit_mixed) {
        std::cout<<"family pre raw projected ray declined (gap, infeasible-point)\n";
        for (int i=0;i<count;++i) {
            auto s=stats[i];
            std::cout<<names[i]<<' '<<s.pre<<' '<<s.raw<<' '<<s.projected<<' '<<s.ray<<' '
                     <<s.declined<<" ("<<s.over<<", "<<s.infeasible<<")\n";
        }
    }
}

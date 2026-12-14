// Planted dyadic development sets only. No external solver is used.
#include "trial.hpp"
#include <array>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <random>
#include <string>
#include <tuple>

namespace {
using namespace xqp;
using Wall=std::chrono::steady_clock;
using R=long double;
using Row=std::map<int,double>;
using Matrix=std::vector<Row>;
constexpr int families=7;
const char* names[families]={"links","windows","exposures","dense","chains","rankbox","separable"};
const char* configs[]={"stock","options","trial"};
struct Problem { Csr p,a; Vec q,l,u,x,y; };
Csr sparse(const Matrix& rows) {
    Csr out;
    for (const auto& row:rows) {
        for (auto [j,v]:row) if (v) { out.col.push_back(j); out.val.push_back(v); }
        out.ptr.push_back(int(out.col.size()));
    }
    return out;
}
Problem generate(int family,int n) {
    std::mt19937 rng(427611+n+family*31337);
    auto sign=[&](){return rng()%2 ? -1.:1.;};
    Matrix p(n),a;
    for (int i=0;i<n;++i) p[i][i]=1.+double(rng()%16)/16;
    auto pair=[&](int i,int j,double w) {
        if (i==j) return;
        p[std::max(i,j)][std::min(i,j)]+=w;
        p[i][i]+=std::abs(w); p[j][j]+=std::abs(w);
    };
    auto boxes=[&]() {
        for(int i=0;i<n;++i) a.push_back({{i,sign()}});
    };
    int neq=0;
    if (family==0) {
        for (int i=0;i<2*n;++i) pair(i%n,int(rng()%n),sign()/16.);
        neq=n/16;
        for (int i=0;i<5*n/4;++i) {
            Row r{{i%n,sign()}};
            while(int(r.size())<3+i%4) {
                int j=neq+int(rng()%(n-neq));
                if (!r.count(j)) r[j]=sign()*(1.+double(rng()%3))/8.;
            }
            a.push_back(r);
        }
    } else if (family==1) {
        for (int i=0;i<n;++i) for(int d=1;d<=3 && d<=i;++d)
            pair(i,i-d,sign()/16.);
        for (int i=0;i<3*n/2;++i) {
            Row r;
            for (int j=0;j<3+i%3;++j) r[(i+j)%n]=sign()*(2.+double(rng()%3))/4.;
            a.push_back(r);
        }
    } else if (family==2) {
        neq=1;
        for (int i=0;i<n/16;++i) {
            Row r;
            for (int j=0;j<n;++j) r[j]=sign()*(1.+double(rng()%3))/32.;
            a.push_back(r);
        }
        boxes();
    } else if (family==3) {
        for (int i=0;i<n;++i) {
            for (int j=0;j<i;++j) pair(i,j,sign()/1024.);
            Row r;
            for(int j=0;j<n;++j) r[j]=sign()*(1.+double(rng()%2))/16.;
            a.push_back(r);
        }
    } else if (family==4) {
        for(int i=0;i<n;++i) p[i][i]=1./256.;
        for(int i=1;i<n;++i) pair(i-1,i,-1.);
        boxes();
        for(int i=1;i<n;++i) a.push_back({{i-1,-1.},{i,1.}});
    } else if (family==5) {
        for(int i=0;i<n;++i) p[i].clear();
        for(int i=0;i<n/2;++i) pair(i,i+n/2,-1.);
        boxes();
        for (int i=0;i<n;++i)
            a.push_back({{i,1.},{(i+3)%n,-.5},{(i+7)%n,.25}});
    } else boxes();
    Problem f;
    f.p=sparse(p); f.a=sparse(a);
    f.x.resize(n); f.q.resize(n);
    for (double& v:f.x) v=(int(rng()%65)-32)/64.;
    f.p.symmetric_product(f.x,f.q);
    for(double& z:f.q) z=-z;
    for (int i=0;i<f.a.rows();++i) {
        double z=f.a.dot(i,f.x);
        bool active=i<neq || (family==4 && i>=n ? i%10<7 : rng()%5==0);
        double y=active ? sign()*(1.+double(rng()%8))/16. : 0.;
        double lo=i<neq||y<0 ? z : z-(1.+double(rng()%8))/8.;
        double hi=i<neq||y>0 ? z : z+(1.+double(rng()%8))/8.;
        if (family<=3 && i>=neq) {
            if (y>=0 && i%7==0) lo=-inf;
            if (y<=0 && i%7==2) hi=inf;
        }
        f.l.push_back(lo); f.u.push_back(hi); f.y.push_back(y);
        f.a.add(i,-y,f.q);
    }
    return f;
}
struct Verdict { bool valid; R primal,projection,station,comp,gap; };
Verdict audit(const Problem& f,const Result& s) {
    int n=f.p.rows(),m=f.a.rows();
    Verdict v{};
    if (s.status!=Status::solved || s.x.size()!=size_t(n) || s.y.size()!=size_t(m))
        return v;
    std::vector<R> g(f.q.begin(),f.q.end());
    R obj=0., optimum=0.;
    for (int i=0;i<n;++i) {
        if (!std::isfinite(s.x[i])) return v;
        obj+=R(f.q[i])*s.x[i]; optimum+=R(f.q[i])*f.x[i];
        for(int k=f.p.ptr[i];k<f.p.ptr[i+1];++k) {
            int j=f.p.col[k]; R a=f.p.val[k];
            g[i]+=a*s.x[j]; if(i!=j) g[j]+=a*s.x[i];
            R h=(i==j?.5L:1.L)*a;
            obj+=h*s.x[i]*s.x[j]; optimum+=h*f.x[i]*f.x[j];
        }
    }
    for (int i=0;i<m;++i) {
        const R lo=f.l[i],hi=f.u[i],y=s.y[i];
        if (!std::isfinite(y)) return v;
        R z=0.;
        for (int k=f.a.ptr[i];k<f.a.ptr[i+1];++k) {
            int j=f.a.col[k]; R t=f.a.val[k];
            z+=t*s.x[j]; g[j]+=t*y;
        }
        v.primal=std::max({v.primal,lo-z,z-hi});
        v.projection=std::max(v.projection,std::abs(z-std::clamp(z+y,lo,hi)));
        if (y!=0.) v.comp=std::max(v.comp,std::abs(y*(z-(y>0?hi:lo))));
    }
    for (R t:g) v.station=std::max(v.station,std::abs(t));
    v.gap=std::abs(obj-optimum)/(1.+std::abs(optimum));
    v.valid=std::max({v.primal,v.projection,v.station,v.comp,v.gap})<=1e-6L;
    return v;
}
template<class T>
void call(const Problem& f,int config,int family,int n,int repeat,std::ostream& log) {
    Options opt;
    opt.abs_tol=opt.rel_tol=1.e-8;
    if(config==1) opt.accelerate_cold=opt.project_updates=true;
    Result s;
    trial::Stats st;
    auto t0=Wall::now(); Wall::time_point t1,t2;
    {
        T solver(f.p,f.a,opt);
        t1=Wall::now(); s=solver.solve(f.q,f.l,f.u); t2=Wall::now();
        if constexpr (requires { solver.stats; }) st=solver.stats;
    }
    auto t3=Wall::now();
    auto ns=[](auto d){return std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();};
    auto v=audit(f,s);
    if (repeat<0) return;
    log<<names[family]<<','<<n<<','<<f.a.rows()<<','<<f.p.val.size()<<','<<f.a.val.size()
       <<','<<configs[config]<<','<<repeat<<','<<ns(t1-t0)<<','<<ns(t2-t1)<<','<<ns(t3-t2)
       <<','<<int(s.status)<<','<<v.valid<<','<<v.primal<<','<<v.projection<<','<<v.station
       <<','<<v.comp<<','<<v.gap<<','<<st.attempted<<','<<st.accepted<<','<<st.fallback
       <<','<<st.iterations<<','<<st.row_visits<<','<<st.row_changes<<','<<st.gradient_products
       <<','<<st.full_scans<<','<<st.audits<<','<<s.factorizations<<','<<s.newton
       <<','<<s.sweeps<<','<<s.krylov<<','<<s.interior<<','<<s.admm<<','<<s.split_steps<<'\n';
}
}
int main() {
    std::cout<<std::setprecision(13);
    std::cout<<"family,n,m,nnz_p,nnz_a,method,rep,setup_ns,solve_ns,release_ns,status,verified,"
               "primal,normal,stationarity,complement,gap,attempted,accepted,fallback,iterations,"
               "row_visits,row_changes,gradient_products,full_scans,audits,factors,newton,sweeps,"
               "krylov,interior,admm,split\n";
    for (int k=0;k<families;++k) for(int n:{96,288}) {
        const auto f=generate(k,n);
        Result planted; planted.x=f.x; planted.y=f.y; planted.status=Status::solved;
        auto c=audit(f,planted);
        if(!c.valid || c.primal || c.projection || c.station || c.comp || c.gap)
            throw std::runtime_error("invalid exact dyadic planted witness");
        for(int rep=-1;rep<7;++rep) for(int i=0;i<3;++i) {
            int id=(i+k+rep+1)%3;
            if(id==2) call<trial::Solver>(f,id,k,n,rep,std::cout);
            else call<xqp::Solver>(f,id,k,n,rep,std::cout);
        }
        std::cout.flush();
    }
}

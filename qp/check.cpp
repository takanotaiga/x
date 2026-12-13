#include "qp.hpp"
#include <iostream>
#include <random>
#include <string>

using namespace xqp;

static void require(bool ok, const std::string& note) {
    if (!ok) throw std::runtime_error(note);
}
static void near(const Vec& x, const Vec& expected, double eps = 2e-6) {
    require(x.size() == expected.size(), "size mismatch");
    for (size_t i = 0; i < x.size(); ++i)
        require(std::abs(x[i] - expected[i]) <= eps, "value mismatch at " + std::to_string(i));
}

static void examples() {
    Csr eye{{0,1,2},{0,1},{1,1}};
    Csr h{{0,1,3},{0,0,1},{4,1,2}};
    Csr a{{0,2,3,4},{0,1,0,1},{1,1,1,1}};
    Solver f(h,a);
    auto s = f.solve({1,1},{1,0,0},{1,.7,.7});
    require(s.status == Status::solved, "simple mixed QP");
    near(s.x, {.3,.7});
    near(s.y, {-2.9,0,.2});
    s = f.solve({1.01,1},{1,0,0},{1,.7,.7});
    require(s.status == Status::solved && s.factorizations == 0, "reuse");
    near(s.x,{.3,.7});
    s = f.solve({1,1},{-inf,0,0},{inf,.7,.7});
    require(s.status == Status::solved, "changed bounds");
    near(s.x,{0,0});
    s = Solver(h,{}).solve({-1,-1},{},{});
    require(s.status == Status::solved, "free QP");
    near(s.x,{1./7,3./7});
    Csr sep{{0,1,2,3},{0,1,0},{-2,1,1}};
    s = Solver(eye,sep).solve({4,-1},{-4,-inf,0},{2,0,inf});
    require(s.status == Status::solved, "signed boxes");
    near(s.x,{0,0}); near(s.y,{0,1,-4});
    s = Solver(eye,sep).solve({0,0},{-4,-inf,3},{2,0,inf});
    require(s.status == Status::primal_infeasible, "disjoint bounds");
    near(s.certificate, {-.5,0,-1});
    Csr psd{{0,1,1},{0},{1}};
    s = Solver(psd,{}).solve({0,-1},{},{});
    require(s.status == Status::dual_infeasible, "recession");
    near(s.certificate,{0,1});
    Csr eq{{0,2,4},{0,1,0,1},{1,1,2,2}};
    s = Solver(psd,eq).solve({0,0},{1,2},{1,2});
    require(s.status == Status::solved, "PSD with duplicate equality");
    near(s.x,{0,1});
    s = Solver(eye,eq).solve({0,0},{1,4},{1,4});
    require(s.status == Status::primal_infeasible, "inconsistent equalities");
    require(s.certificate.size() == 2 && s.certificate[0] > 0 &&
            s.certificate[0] == -2*s.certificate[1], "duplicate-row ray");
    // Small absolute residuals do not imply nullspace membership.
    Csr tiny_pd{{0,1,3},{0,0,1},{2e-13,1e-13,2e-13}};
    Csr tiny_row{{0,2},{0,1},{1e-13,1e-13}};
    Csr zero{{0,0,0},{},{}};
    auto not_ray = [](const Result& r) {
        require(r.status != Status::primal_infeasible &&
                r.status != Status::dual_infeasible, "spurious numerical certificate");
    };
    not_ray(Solver(tiny_pd,{}).solve({-1,-1},{},{}));
    s = Solver(eye,tiny_row).solve({0,0},{1},{1});
    require(s.status == Status::solved, "tiny equality and large primal coordinates");
    near(s.x,{5e12,5e12},.01);
    not_ray(Solver(zero,tiny_row).solve({-1,-1},{-inf},{1}));
    Csr underflow{{0,1},{0},{1e-320}};
    not_ray(Solver(zero,underflow).solve({-1,0},{-inf},{1}));
    Csr zero_row{{0,2,2},{0,1},{1,1}};
    s = Solver(eye,zero_row).solve({0,0},{1e8,1},{1e8,1});
    require(s.status == Status::primal_infeasible, "inconsistent empty row");
    near(s.certificate,{0,-1});
    Csr free_row{{0,2,3},{0,1,1},{1,1,1}};
    s = Solver(eye,free_row).solve({-1e9,1},{-inf,10},{inf,inf});
    require(s.status == Status::solved && std::abs(s.x[1]-10) < 1e-6, "large free row");
    Csr rank_one{{0,1,3},{0,0,1},{1,1,1}};
    s = Solver(rank_one,{}).solve({-1e9,-999999999},{},{});
    require(s.status != Status::solved && s.status != Status::primal_infeasible,
            "nullspace descent masked by large gradient");
    Csr lp{{0,0,0,0},{},{}};
    Csr extreme{{0,3,5,7},{0,1,2,0,2,0,1},{1e22,1,-1e22,1,-1,1,-1}};
    // Equalities force all coordinates equal and the first row then gives
    // x[0] <= 0. Ray [1,1,1] is not feasible, even in long-double arithmetic.
    s = Solver(lp,extreme).solve({-1,-1,-1},{-inf,0,0},{0,0,0});
    not_ray(s);
    if (s.status == Status::solved) near(s.x,{0,0,0});
    Csr eye3{{0,1,2,3},{0,1,2},{1,1,1}};
    Csr cancel{{0,3},{0,1,2},{1e17,1,-1e17}};
    for (double lower : {-inf,0.}) {
        s = Solver(eye3,cancel).solve({-1,-1,-1},{lower},{0});
        not_ray(s);
        if (s.status == Status::solved)
            require(s.x[0] < s.x[2] || s.x[1] <= 2e-7, "lost middle term");
    }
    Csr medium{{0,3},{0,1,2},{1e5,1,-1e5}};
    s = Solver(eye3,medium).solve({-1e5,-5e-7,-1e5},{-inf},{0});
    not_ray(s);
    if (s.status == Status::solved)
        require(s.x[0] < s.x[2] || s.x[1] <= 2e-7, "lost medium term");
    Csr triple{{0,2,4},{0,1,0,1},{1,1,3,3}};
    s = Solver(eye,triple).solve({0,0},{1,4},{1,4});
    require(s.status == Status::primal_infeasible, "integer multiplier recovery");
    near(s.certificate,{3,-1});
    Csr rank_three{{0,1,3},{0,0,1},{1,3,9}};
    s = Solver(rank_three,{}).solve({-3,1},{},{});
    require(s.status == Status::dual_infeasible, "integer descent recovery");
    near(s.certificate,{3,-1});
    Csr scaled_row{{0,2},{0,1},{1e-12,1e-12}};
    s = Solver(eye,scaled_row).solve({0,0},{1e-8},{1e-8});
    require(s.status == Status::solved, "small equality row");
    near(s.x,{5000,5000},1e-4);
    Csr many;
    for (int i = 0; i < 13; ++i) {
        many.col.insert(many.col.end(),{0,1});
        many.val.insert(many.val.end(),{1.,i==0 ? 1. : -.5});
        many.ptr.push_back(static_cast<int>(many.col.size()));
    }
    Vec ulo(13,-inf), uhi(13,10.);
    uhi[0] = 1.;
    s = Solver(eye,many).solve({-2,-2},ulo,uhi);
    require(s.status == Status::solved && s.interior > 0, "reduced predictor-corrector");
    near(s.x,{.5,.5});
    near({s.y[0]},{1.5});
    Csr copy{{0,2,4},{0,1,0,1},{1,1,1,1}};
    s = Solver(eye,copy).solve({0,0},{0,1e-13},{0,1e-13});
    require(s.status == Status::primal_infeasible, "contradiction below tolerance");
    near(s.certificate,{1,-1});
    double small = std::scalbn(1.,-13);
    Csr close{{0,2,4},{0,1,0,1},{1,1,1,1+small}};
    Solver near_dependent(eye,close);
    s = near_dependent.solve({0,0},{0,small},{0,small});
    require(s.status == Status::solved, "nearly dependent equalities");
    near(s.x,{-1,1});
    s = near_dependent.solve({0,0},{0,2*small},{0,2*small});
    require(s.status == Status::solved && s.factorizations == 0, "equality factor cache");
    near(s.x,{-2,2});
    Options admm; admm.max_newton = 0;
    s = Solver(h,a,admm).solve({1,1},{1,0,0},{1,.7,.7});
    require(s.status == Status::solved && s.admm > 0, "ADMM fallback");
    near(s.x,{.3,.7});
    Options tiny; tiny.max_profile = 1;
    s = Solver(h,a,tiny).solve({1,1},{1,0,0},{1,.7,.7});
    require(s.status == Status::profile_limit, "memory cap");
    bool invalid = false;
    try { Solver bad(h,{{0,4,1},{1},{0}}); }
    catch (const std::invalid_argument&) { invalid = true; }
    require(invalid,"reject malformed matrix");
}

// Independent oracle: choose primal and complementary dual variables, construct
// the linear term by summation, then check the unique optimum (strictly PD P).
static void planted(int n, bool dense, int seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> val(-1,1);
    Csr h,a;
    Vec x(n),q(n),l,u;
    for (auto& t : x) t = val(rng);
    for (int j = 0; j < n; ++j) {
        for (int k = dense ? 0 : std::max(0,j-1); k <= j; ++k) {
            double z = j == k ? 2. : dense ? val(rng)/n : -.25;
            h.col.push_back(k); h.val.push_back(z);
            q[j] -= z*x[k];
            if (j != k) q[k] -= z*x[j];
        }
        h.ptr.push_back(static_cast<int>(h.val.size()));
    }
    for (int i = 0; i < n-1; ++i) {
        double y = i%5 == 0 ? -0.5 : i%5 == 1 ? 0.4 : 0;
        double b = 0;
        for (int j = dense ? 0 : i; j < (dense ? n : i+2); ++j) {
            double z = dense ? val(rng)/std::sqrt(n) : (j==i ? 1 : -.5);
            a.col.push_back(j); a.val.push_back(z);
            b += z*x[j]; q[j] -= z*y;
        }
        a.ptr.push_back(static_cast<int>(a.val.size()));
        l.push_back(y < 0 || i%7 == 2 ? b : b-1);
        u.push_back(y > 0 || i%7 == 2 ? b : b+1);
    }
    auto s = Solver(h,a).solve(q,l,u);
    require(s.status == Status::solved, "planted problem " + std::to_string(seed));
    near(s.x,x,1e-5);
}
// Non-local pairs occupy a quadratic envelope but their true factor
// has only linear support. Test a tight profile budget and a changed RHS.
static void wide_sparse() {
    constexpr int n = 4096, half = n/2;
    Csr h,a;
    for (int i = 0; i < n; ++i) {
        if (i >= half) { h.col.push_back(i-half); h.val.push_back(-.5); }
        h.col.push_back(i); h.val.push_back(2.);
        h.ptr.push_back(static_cast<int>(h.col.size()));
        if (i < half) {
            a.col.insert(a.col.end(),{i,i+half});
            a.val.insert(a.val.end(),{1.,1.});
            a.ptr.push_back(static_cast<int>(a.col.size()));
        }
    }
    Options options;
    options.max_profile = 4*n;
    detail::Profile profile;
    require(profile.build(h,a,Ids(half,1),0.,Vec(half),options.max_profile) && profile.compressed,
            "symbolic support under tight memory budget");
    Vec primal(n), dual(half,2.);
    profile.solve(primal,dual);
    near(primal,Vec(n,1.)); near(dual,Vec(half,-1.5));
    Solver f(h,a,options);
    for (double value : {1.,2.}) {
        Vec b(half,2*value);
        auto s = f.solve(Vec(n,0.),b,b);
        require(s.status == Status::solved && s.factorizations == 0, "disjoint coupled strips");
        near(s.x,Vec(n,value));
        near(s.y,Vec(half,-1.5*value));
    }
}
// Scrambled long-range constraints stress variable and certificate scattering.
static void irregular() {
    constexpr int n = 256, k = n/2;
    Csr p,a,boxes;
    Vec x(n),q(n),lo(n),hi(n),y(n);
    for (int i = 0; i < n; ++i) x[i] = i%7-3;
    for (int i = 0; i < n; ++i) {
        if (i) { p.col.push_back(i-1); p.val.push_back(-.25); }
        p.col.push_back(i); p.val.push_back(2.);
        p.ptr.push_back(static_cast<int>(p.col.size()));
        q[i] = -2*x[i] + .25*((i ? x[i-1] : 0.)+(i+1 < n ? x[i+1] : 0.));
        boxes.col.push_back((3*i)%n);
        boxes.val.push_back(i%2 ? -2. : .5);
        boxes.ptr.push_back(i+1);
    }
    for (int i = 0; i < n; ++i) {
        int far = (i+k)%n;
        int other = (i+29)%n;
        Ids idx{i,far,other};
        std::sort(idx.begin(),idx.end());
        for (int j : idx) {
            a.col.push_back(j);
            a.val.push_back(j==i ? 1. : j==far ? .15 : .08);
        }
        a.ptr.push_back(static_cast<int>(a.col.size()));
        double target = x[i]+.15*x[far]+.08*x[other];
        y[i] = i%5 == 0 ? -.25 : i%5 == 1 ? .25 : 0.;
        lo[i] = y[i] < 0 ? target : target-2.;
        hi[i] = y[i] > 0 ? target : target+2.;
        q[i] -= y[i]; q[far] -= .15*y[i]; q[other] -= .08*y[i];
    }
    auto s = Solver(p,a).solve(q,lo,hi);
    require(s.status == Status::solved, "scrambled mixed rows");
    near(s.x,x); near(s.y,y);

    // A strongly diagonally dominant stencil with signed permuted boxes.
    Csr stencil;
    for (int i = 0; i < n; ++i) {
        q[i] = -2*x[i];
        for (int d : {23,1}) {
            if (i>=d) {
                stencil.col.push_back(i-d);
                stencil.val.push_back(-.1);
                q[i] += .1*x[i-d];
            }
            if (i+d<n) q[i] += .1*x[i+d];
        }
        stencil.col.push_back(i);
        stencil.val.push_back(2.);
        stencil.ptr.push_back(static_cast<int>(stencil.col.size()));
    }
    for (int i = 0; i < n; ++i) {
        double b = boxes.val[i]*x[boxes.col[i]];
        lo[i] = b-(y[i]>=0);
        hi[i] = b+(y[i]<=0);
        q[boxes.col[i]] -= boxes.val[i]*y[i];
    }
    s = Solver(stencil,boxes).solve(q,lo,hi);
    require(s.status == Status::solved && s.sweeps > 0, "contractive box sweep");
    near(s.x,x); near(s.y,y);

    // A null coordinate in a nonlocal Hessian yields an original-order ray.
    Csr singular;
    constexpr int free = 42;
    for (int i = 0; i < n; ++i) {
        if (i>=k && i-k != free) {
            singular.col.push_back(i-k);
            singular.val.push_back(-.25);
        }
        if (i != free) {
            singular.col.push_back(i);
            singular.val.push_back(2.);
        }
        singular.ptr.push_back(static_cast<int>(singular.col.size()));
    }
    q.assign(n,0.);
    q[free] = -1.;
    s = Solver(singular,{}).solve(q,{},{});
    require(s.status == Status::dual_infeasible, "scrambled ray");
    q[free] = 1.;
    near(s.certificate,q);
}

// Dense positive-definite Gram blocks with non-multiple-of-four dimensions.
// Exercise repeated and changing equality sets, signed faces, size limits,
// and a semidefinite problem where the SPD route must decline.
static void dense_sequence() {
    for (int n : {60,61,62,63}) {
        Csr h, a;
        const int m = n/4;
        Vec x(n), q(n), y(m), b(m), lo(m), hi(m);
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j <= i; ++j) {
                h.col.push_back(j);
                h.val.push_back((i==j ? 2. : 0.) + (i%5-2)*(j%5-2)/double(n));
            }
            h.ptr.push_back(int(h.col.size()));
        }
        for (int i = 0; i < m; ++i) {
            for (int j = 0; j < n; ++j) {
                a.col.push_back(j);
                a.val.push_back((i==j ? 1. : 0.) + ((i+j)%7-3)/(4.*n));
            }
            a.ptr.push_back(int(a.col.size()));
        }
        Solver s(h,a);
        for (int t = 0; t < 8; ++t) {
            for (int i = 0; i < n; ++i) x[i] = .2*((i+3*t)%13-6);
            for (int i = 0; i < m; ++i) y[i] = .15*((i+5*t)%3-1);
            double z = 0.;
            for (int j = 0; j < n; ++j) z += (j%5-2)*x[j]/n;
            for (int j = 0; j < n; ++j) {
                q[j] = -2*x[j]-(j%5-2)*z;
                for (int i = 0; i < m; ++i)
                    q[j] -= ((i==j ? 1. : 0.)+((i+j)%7-3)/(4.*n))*y[i];
            }
            for (int i = 0; i < m; ++i) {
                b[i] = x[i];
                for (int j = 0; j < n; ++j) b[i] += ((i+j)%7-3)*x[j]/(4.*n);
                bool eq = t<2 || t>=6 || i%4==0;
                lo[i] = eq || y[i]<0 ? b[i] : -inf;
                hi[i] = eq || y[i]>0 ? b[i] : inf;
            }
            auto r = s.solve(q,lo,hi);
            require(r.status==Status::solved, "dense mixed sequence");
            near(r.x,x); near(r.y,y);
            if (t==0) require(r.factorizations==2, "primal and condensed factors");
            if (t==1 || t==7) require(r.factorizations==0, "dense equality cache");
        }
        Options budget;
        budget.max_profile = 4;
        auto capped = Solver(h,a,budget).solve(q,lo,hi);
        require(capped.status==Status::profile_limit, "dense profile limit");
        for (double& v : h.val) v = 1.;
        auto rank_one = Solver(h,{}).solve(Vec(n,-1.),{},{});
        require(rank_one.status==Status::solved, "PSD fallback");
        require(std::abs(std::accumulate(rank_one.x.begin(),rank_one.x.end(),0.)-1.) < 1e-6,
                "rank-one optimum");
    }
}

// A signed incidence graph closes a dependent cycle. The anchored component
// has a unique primal solution but may have many dual solutions.
static void constrained_graph() {
    constexpr int n = 257, m = n+1;
    Csr p, a;
    Vec target(n),q(n), b(m);
    for (int i = 0; i < n; ++i) target[i] = .125*(i%11-5);
    for (int i = 0; i < n; ++i) {
        p.col.push_back(i); p.val.push_back(2.);
        p.ptr.push_back(i+1);
        int j = (i+103)%n;
        double c = i%2 ? -2. : .5;
        a.col.insert(a.col.end(),{std::min(i,j),std::max(i,j)});
        a.val.insert(a.val.end(),{c,-c});
        a.ptr.push_back(int(a.col.size()));
        b[i] = c*(target[std::min(i,j)]-target[std::max(i,j)]);
    }
    a.col.push_back(0); a.val.push_back(-2.); a.ptr.push_back(int(a.col.size()));
    b[n] = -2.*target[0];
    Options opts;
    opts.max_profile = 8; // No full-system factor can fit.
    Solver solver(p,a,opts);
    auto verify = [&](const Result& s,const Vec& expected) {
        require(s.status==Status::solved && s.sweeps > 0 && !s.factorizations,"graph solve");
        near(s.x,expected);
        Vec residual(n);
        for (int i = 0; i < n; ++i) residual[i] = 2*s.x[i]+q[i];
        for (int i = 0; i < m; ++i) a.add(i,s.y[i],residual);
        near(residual,Vec(n));
    };
    verify(solver.solve(q,b,b),target);
    b[7] += .125;
    auto bad = solver.solve(q,b,b);
    require(bad.status==Status::primal_infeasible &&
            bad.certificate.size()==size_t(m), "contradictory cycle certificate");
    b[7] -= .125;
    verify(solver.solve(q,b,b),target);

    // Open most arcs, then constrain alternating signs. The free components
    // require a Krylov solve because of cross-component Hessian entries.
    Csr h;
    Vec lo(m),hi(m),y(m);
    for (int i = 0; i < n; ++i) {
        if (i) { h.col.push_back(i-1); h.val.push_back(-.3); }
        h.col.push_back(i); h.val.push_back(2.);
        h.ptr.push_back(int(h.col.size()));
    }
    Solver mixed(h,a,opts);
    for (int t = 0; t < 4; ++t) {
        for (int i = 0; i < n; ++i)
            q[i] = -2*target[i]+.3*((i ? target[i-1] : 0.)+(i+1<n ? target[i+1] : 0.));
        for (int i = 0; i < m; ++i) {
            y[i] = (i+t)%8==0 ? -.4 : (i+t)%8==1 ? .5 : 0.;
            lo[i] = y[i]<0 ? b[i] : b[i]-1.;
            hi[i] = y[i]>0 ? b[i] : b[i]+1.;
            a.add(i,-y[i],q);
        }
        auto s = mixed.solve(q,lo,hi);
        require(s.status==Status::solved && s.sweeps>0 && s.krylov>0 &&
                !s.factorizations,"quotient graph solve");
        near(s.x,target); near(s.y,y);
    }
}

static void signed_certificate() {
    Csr h{{0,1,2,3},{0,1,2},{1.,1.,1.}};
    Csr a{{0,2,4,6},{0,1,1,2,0,2},{3.,-3.,5.,-5.,-7.,7.}};
    Solver solver(h,a);
    Vec q(3), b{3.*0x1p80,5.,-7.*0x1p80};
    auto s = solver.solve(q,b,b);
    require(s.status==Status::primal_infeasible && s.certificate.size()==3,
            "cancelled cycle proof");
    const Vec& v = s.certificate;
    require(3*v[0] == 5*v[1] && 5*v[1] == 7*v[2] && v[0] < 0,
            "signed three-mantissa cycle");
    b = {0.,0.,0.};
    s = solver.solve(q,b,b);
    require(s.status==Status::solved && s.certificate.empty(),"no stale cycle");
    b[1] = -0x1p-52;
    s = solver.solve(q,b,b);
    require(s.status==Status::primal_infeasible && s.certificate[0] > 0,
            "exact contradiction below tolerance");
}

// Mixed signed singleton and nonlocal three-term rows. Force a matrix-free
// solve, then change the linear term, faces, equalities and both bounds.
static void multirow() {
    constexpr int n = 256, m = 2*n;
    Csr a;
    for (int i=0; i<n; ++i) {
        std::vector<std::pair<int,double>> row{
            {i,1.},{(i+71)%n,-.125},{(i+129)%n,.25}};
        std::sort(row.begin(),row.end());
        for (auto [j,v] : row) {
            a.col.push_back(j);
            a.val.push_back(v);
        }
        a.ptr.push_back(int(a.col.size()));
    }
    for (int i=0; i<n; ++i) {
        a.col.push_back(i);
        a.val.push_back(i%2 ? -2. : .5);
        a.ptr.push_back(int(a.col.size()));
    }
    Options opt;
    opt.max_profile = 8;
    for (bool lp : {false,true}) {
        Csr p;
        for (int i=0; i<n; ++i) {
            if (!lp) {
                if (i>=n/2) {
                    p.col.push_back(i-n/2);
                    p.val.push_back(-.25);
                }
                p.col.push_back(i);
                p.val.push_back(4.);
            }
            p.ptr.push_back(int(p.col.size()));
        }
        Solver solver(p,a,opt);
        for (int k=0; k<3; ++k) {
            Vec x(n),q(n),l(m),u(m),error(n);
            for (int i=0; i<n; ++i) x[i] = ((5*i+k)%17-8)/16.;
            p.symmetric_product(x,q);
            for (double& v : q) v = -v;
            for (int i=0; i<m; ++i) {
                int t = (i%n+k)%11;
                bool eq = i<n && t==0;
                bool active = i<n ? (t==1 || t==2) : (t==3 || t==4);
                double y = active || eq ? (i%3 ? -.25 : .5) : 0.;
                double b = a.dot(i,x);
                l[i] = b-(eq || y<0 ? 0. : 1.);
                u[i] = b+(eq || y>0 ? 0. : 1.);
                a.add(i,-y,q);
            }
            auto s = solver.solve(q,l,u);
            require(s.status==Status::solved && s.sweeps>0 &&
                    (lp || s.krylov>0) && !s.factorizations,"multiface solve");
            if (!lp) near(s.x,x);
            p.symmetric_product(s.x,error);
            for (int i=0; i<n; ++i) error[i]+=q[i];
            for (int i=0; i<m; ++i) {
                a.add(i,s.y[i],error);
                double z = a.dot(i,s.x);
                require(std::abs(z-std::clamp(z+s.y[i],l[i],u[i]))<1e-6,
                        "multiface normal cone");
            }
            near(error,Vec(n),1e-6);
        }
    }
}

// Probe each narrow-system boundary. The zero-cost cases have an exact
// free minimizer. A mixed-sign nonzero case also exercises border updates.
static void narrow_intervals() {
    enum Shape { plain, wide_p, wide_a, many, half, equality, tight };
    auto run = [](int n,int m,Shape shape,bool expected,bool active=false) {
        Csr p,a;
        for (int i=0; i<n; ++i) {
            if (i==n-1) {
                p.col.push_back(0);
                p.val.push_back(.125);
            }
            if (shape==wide_p && i==5) {
                p.col.push_back(2);
                p.val.push_back(.125);
            }
            if (i>1) {
                p.col.push_back(i-2); p.val.push_back(-.25);
            }
            p.col.push_back(i); p.val.push_back(2.);
            p.ptr.push_back(int(p.col.size()));
        }
        Vec l(m,-1.),u(m,1.),target(n),q(n);
        if (active) for (int i=0; i<n; ++i) target[i]=.0625*(i%9-4);
        p.symmetric_product(target,q);
        for (double& v:q) v=-v;
        for (int i=0; i<m; ++i) {
            if (i<n) {
                a.col.push_back(i); a.val.push_back(1.);
            } else if (i==n && shape==many) {
                a.col.insert(a.col.end(),{0,1,2,3});
                a.val.insert(a.val.end(),{1.,.5,-.5,1.});
            } else if (i==n && shape==wide_a) {
                a.col.insert(a.col.end(),{1,4});
                a.val.insert(a.val.end(),{1.,-.25});
            } else if (i==n) {
                a.col.insert(a.col.end(),{0,n-2,n-1});
                a.val.insert(a.val.end(),{.5,.25,-1.});
            } else {
                int j=i%(n-2);
                a.col.insert(a.col.end(),{j,j+1,j+2});
                a.val.insert(a.val.end(),{1.,-.25,.5});
            }
            a.ptr.push_back(int(a.col.size()));
            if (active && i%5==0) {
                double b=a.dot(i,target);
                if (i%2) {
                    l[i]=b;
                    a.add(i,.25,q);
                } else {
                    u[i]=b;
                    a.add(i,-.5,q);
                }
            }
        }
        if (shape==half) l[1]=-inf;
        if (shape==equality) l[1]=u[1]=0.;
        Options o;
        if (shape==tight) o.max_profile=4*size_t(n+2)-1;
        auto s=Solver(p,a,o).solve(q,l,u);
        std::string name="band "+std::to_string(n)+":"+std::to_string(m)
                         +":"+std::to_string(shape);
        require((s.band_iterations>0)==expected && s.band_iterations<=40,name);
        require(s.status==Status::solved,name+" solve");
        near(s.x,target);
    };
    run(47,94,plain,false);
    run(48,95,plain,false);
    run(48,96,plain,true,true);
    run(48,192,plain,true);
    run(48,193,plain,false);
    for (Shape s:{wide_p,wide_a,many,half,equality,tight}) run(64,128,s,false);
    run(65536,131072,plain,true);
    run(65537,131074,plain,false);
}

// Signed singleton elimination, one-sided boxes, changing faces and
// moderately coupled dense curvature. Retain the original-domain KKT test.
static void signed_pins() {
    constexpr int n=64;
    Csr p,a;
    for (int i=0; i<n; ++i) {
        for (int j=0; j<=i; ++j) {
            p.col.push_back(j);
            p.val.push_back((i==j ? 2. : 0.) + (i%2==j%2 ? 1. : -1.)/64.);
        }
        p.ptr.push_back(int(p.col.size()));
        a.col.push_back(i);
        a.val.push_back(i%3 ? -.5 : 2.);
        a.ptr.push_back(int(a.col.size()));
    }
    for (int j=0; j<n; j+=4) {
        a.col.insert(a.col.end(),{j,j+3});
        a.val.insert(a.val.end(),{.25,1.});
        a.ptr.push_back(int(a.col.size()));
    }
    Solver solver(p,a);
    int m=a.rows();
    for (int k=0; k<3; ++k) {
        Vec x(n),q(n),l(m),u(m);
        for (int j=0; j<n; ++j) x[j]=((j+5*k)%13-6)/32.;
        p.symmetric_product(x,q);
        for (double& z:q) z=-z;
        for (int t=0; t<m; ++t) {
            double b=a.dot(t,x);
            bool active=t<n ? t%4!=3 : t%3==1;
            double y=active ? ((k+t)%2 ? -.25 : .5) : 0.;
            if (k==2 && t==2) y=0x1p-23;
            l[t]=y<0 ? b : (t%3 ? b-1. : -inf);
            u[t]=y>0 ? b : (t%3==1 ? inf : b+1.);
            if (k==2 && t==11) u[t]=b+0x1p-25;
            a.add(t,-y,q);
        }
        auto s=solver.solve(q,l,u);
        require(s.status==Status::solved && (k==2 || s.pin_solved),"signed pins");
        near(s.x,x);
        Vec error(n);
        p.symmetric_product(s.x,error);
        for (int j=0; j<n; ++j) error[j]+=q[j];
        for (int i=0; i<m; ++i) {
            a.add(i,s.y[i],error);
            double z=a.dot(i,s.x);
            require(std::abs(z-std::clamp(z+s.y[i],l[i],u[i]))<1e-6,
                    "signed pins original bounds");
        }
        near(error,Vec(n),1e-6);
    }
    // Extreme, duplicate or collapsed singleton coefficients must not
    // reach the new quotient routine. A harmless zero objective lets the
    // ordinary solver recover without relying on that optimization.
    for (double c : {0.,0x1p-40,-0x1p-40,0x1p40,-0x1p40}) {
        Csr copy=a;
        copy.val[1]=c;
        auto s=Solver(p,copy).solve(Vec(n),Vec(m,-1.),Vec(m,1.));
        require(!s.pin_attempted && !s.pin_solved && s.status==Status::solved,
                "unsafe signed quotient bypass");
        near(s.x,Vec(n));
    }
    Csr copy=a;
    copy.col[1]=0;
    auto s=Solver(p,copy).solve(Vec(n),Vec(m,-1.),Vec(m,1.));
    require(!s.pin_attempted && s.status==Status::solved,"duplicate pin bypass");
    s=Solver(p,a).solve(Vec(n),Vec(m,-1.),Vec(m,1.));
    require(s.pin_attempted && !s.pin_solved && s.status==Status::solved,
            "too many movable coordinates must fall back");
    near(s.x,Vec(n));
}

// A failed call and a finite/infinite endpoint change must invalidate
// history. The cache cannot replace checks against the current data.
static void prediction() {
    constexpr int n=64;
    Csr p,a;
    for (int i=0; i<n; ++i) {
        for (int j=0; j<=i; ++j) {
            p.col.push_back(j); p.val.push_back(i==j ? 2. : .015625);
        }
        p.ptr.push_back(int(p.col.size()));
    }
    for (int j=0; j<n; j+=2) {
        a.col.insert(a.col.end(),{j,j+1});
        a.val.insert(a.val.end(),{1.,.5});
        a.ptr.push_back(int(a.col.size()));
    }
    // Duplicate may later be changed into a contradictory equality.
    a.col.insert(a.col.end(),{0,1});
    a.val.insert(a.val.end(),{1.,.5});
    a.ptr.push_back(int(a.col.size()));
    Solver f(p,a);
    Vec q(n),lo(a.rows(),-1.),hi(a.rows(),1.);
    auto probe=[&](bool expect) {
        auto s=f.solve(q,lo,hi);
        require(s.predicted==expect && s.status==Status::solved,"predictor admission");
        Vec e(n);
        p.symmetric_product(s.x,e);
        for (int j=0; j<n; ++j) e[j]+=q[j];
        for (int i=0; i<a.rows(); ++i) {
            double z=a.dot(i,s.x);
            require(std::abs(z-std::clamp(z+s.y[i],lo[i],hi[i]))<1e-6,
                    "prediction cone");
            a.add(i,s.y[i],e);
        }
        near(e,Vec(n),1e-6);
    };
    probe(false);
    q[2]=-.125; hi[2]=.9375;
    probe(true);
    hi[2]=inf;
    probe(false);
    hi[2]=.9375;
    probe(false);
    lo[0]=hi[0]=0.; lo.back()=hi.back()=.25;
    auto bad=f.solve(q,lo,hi);
    require(bad.status==Status::primal_infeasible && !bad.predicted,
            "false prediction on inconsistent duplicate");
    lo[0]=lo.back()=-1.; hi[0]=hi.back()=1.;
    probe(false);
    q[0]=-1.;
    probe(false);
    q[0]=-.9375;
    probe(true);
}

// Isolate the interval continuation path. One permitted direct step
// forces a barrier solve cold, then success or a real reset on updates.
static void projected_intervals() {
    constexpr int n=96;
    Csr p,a;
    for (int i=0; i<n; ++i) {
        if (i) { p.col.push_back(i-1); p.val.push_back(-.125); }
        p.col.push_back(i); p.val.push_back(2.);
        p.ptr.push_back(int(p.col.size()));
        int j=i==n-1 ? i-1 : i+1;
        a.col.insert(a.col.end(),{std::min(i,j),std::max(i,j)});
        a.val.insert(a.val.end(),{i<j ? 1. : .125, i<j ? .125 : 1.});
        a.ptr.push_back(int(a.col.size()));
    }
    Options o;
    o.max_newton=1;
    require(!o.project_updates,"opt-in only");
    Solver base(p,a,o);
    o.project_updates=true;
    Solver trial(p,a,o);
    Vec q(n,.15),lo(n,-.03125),hi(n,.03125);
    auto step=[&](int count,bool expected) {
        auto b=base.solve(q,lo,hi);
        auto s=trial.solve(q,lo,hi);
        require(s.status==Status::solved && b.status==s.status,"interval status");
        require(!b.projected_steps && !b.projected_solved,"disabled projection");
        require(s.projected_steps==count && s.projected_solved==expected,
                "attempt and success must differ on reset");
        if (!expected) {
            require(b.x==s.x && b.y==s.y,"unchanged fallback output");
            require(s.factorizations==b.factorizations+count,"reset work counted");
        }
        near(s.x,b.x);
        Vec grad(n);
        p.symmetric_product(s.x,grad);
        for (int j=0; j<n; ++j) grad[j]+=q[j];
        for (int j=0; j<n; ++j) {
            double z=a.dot(j,s.x);
            require(std::abs(z-std::clamp(z+s.y[j],lo[j],hi[j]))<1e-6,
                    "interval projection residual");
            a.add(j,s.y[j],grad);
        }
        near(grad,Vec(n),1e-6);
    };
    step(0,false);
    q[4]+=.01; hi[5]+=.01;
    step(1,true);
    // A sign flip forces the sole correction to be rejected.
    q[4]=-.1;
    step(1,false);
    step(1,true);
    // The old signs must not be tried after a jump or a mask change.
    q[4]=1.;
    step(0,false);
    hi[2]=inf;
    step(0,false);
    hi[2]=.03125;
    step(0,false);
    step(1,true);
}

// Cold splitting is opt-in. Cover a genuinely singular dense Gram
// matrix, nonlocal storage of a narrow ring, and a rejected trial.
static void split_cold() {
    Options o;
    require(!o.accelerate_cold,"cold acceleration is optional");
    o.accelerate_cold=true;
    {
        constexpr int n=64;
        Csr p,a;
        for (int i=0; i<n; ++i) {
            for (int j=0; j<=i; ++j) {
                p.col.push_back(j);
                p.val.push_back(1./n);
            }
            for (int j=0; j<n; ++j) {
                a.col.push_back(j);
                a.val.push_back(1./512+(i==j));
            }
            p.ptr.push_back(int(p.col.size()));
            a.ptr.push_back(int(a.col.size()));
        }
        Solver f(p,a,o);
        auto r=f.solve(Vec(n,-1.),Vec(n,-1.),Vec(n,.5625));
        require(r.status==Status::solved && r.split_solved && r.split_steps>1,
                "singular dense split");
        near(r.x,Vec(n,.5));
        near(r.y,Vec(n,4./9));
        auto next=f.solve(Vec(n,-1.),Vec(n,-1.),Vec(n,.5625));
        require(!next.split_steps && !next.split_solved,"only on first solve");
        Vec q(n,-1.),l(n,-1.),u(n,.5625);
        l[0]=u[0]=0.;
        require(!Solver(p,a,o).solve(q,l,u).split_steps,"equalities bypass split");
        l[0]=-inf;
        require(!Solver(p,a,o).solve(q,l,u).split_steps,"one sided bypass split");
    }
    {
        constexpr int n=96;
        Csr p,a;
        for (int i=0; i<n; ++i) {
            int left=(i+n-37)%n,right=(i+37)%n;
            for (int j=0; j<n; ++j) {
                if (j<=i && (j==i || j==left || j==right)) {
                    p.col.push_back(j);
                    p.val.push_back(j==i ? 2. : -.25);
                }
                if (j==i || j==left) {
                    a.col.push_back(j);
                    a.val.push_back(j==i ? 1. : -.25);
                }
            }
            p.ptr.push_back(int(p.col.size()));
            a.ptr.push_back(int(a.col.size()));
        }
        Vec q(n,-1.),lo(n,-1.),hi(n,.075);
        auto r=Solver(p,a,o).solve(q,lo,hi);
        require(r.status==Status::solved && r.split_solved,"reordered sparse split");
        near(r.x,Vec(n,.1));
        near(r.y,Vec(n,.85/.75));
        o.max_admm=1;
        auto rejected=Solver(p,a,o).solve(q,lo,hi);
        o.accelerate_cold=false;
        auto reset=Solver(p,a,o).solve(q,lo,hi);
        require(!rejected.split_solved && rejected.split_steps==1 &&
                rejected.factorizations==reset.factorizations+1,
                "rejected work retained");
        require(reset.status==Status::solved && rejected.status==reset.status &&
                rejected.x==reset.x && rejected.y==reset.y,"cold fallback unchanged");
    }
}

int main() {
    split_cold();
    projected_intervals();
    prediction();
    signed_pins();
    narrow_intervals();
    multirow();
    signed_certificate();
    constrained_graph();
    dense_sequence();
    irregular();
    examples();
    wide_sparse();
    for (int seed = 0; seed < 24; ++seed) {
        planted(12+seed,true,seed);
        planted(128+seed,false,seed);
    }
    planted(8192,false,42);
    std::cout << "xqp: examples, certificates and 49 planted QPs passed\n";
}

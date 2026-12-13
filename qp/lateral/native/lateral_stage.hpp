#pragma once
// Offline model of lateral_cases.py. This is a benchmark representation,
// not a controller. Matrices are column-major; S and C are 1-by-5 rows.
#include <algorithm>
#include <cmath>

namespace lateral {
struct Stage {
    double A[25], B[5], b[5];             // x_next = A x + B u + b
    double Q[25], S[5], R, q[5], r;       // half quadratic, cross term u S x
    double C[5], D, lbu, ubu, lg, ug;     // input box, then bounds on C x + D u
    double offset;                         // stage objective constant
};

struct Horizon { Stage s[51]; };

// x = (lateral error, yaw error, steering, previous input, older input).
// x0 is known and eliminated, so nx[0]=0. nx[1..50]=5, nu[0..49]=1,
// nu[50]=0. The terminal stage has only a state cost.
inline void build(Horizon& h, const double* v, const double* k,
                  const double* smooth_k, const double* initial,
                  double prev, double older) {
    constexpr double dt = .1, cp = .03, lag = .27, length = 2.7;
    constexpr double limit = .610865, accel = 1.e-6;
    constexpr double rad = 3.14159265358979323846 / 180.;
    constexpr double z = dt / (2 * lag), e = (1-z)/(1+z), f = 2*z/(1+z);
    h = {};
    for (int i = 0; i < 50; ++i) {
        Stage& t = h.s[i];
        const double d = std::clamp(std::atan(length*k[i]), -limit, limit);
        const double c = std::cos(d), slope = v[i] / length / (c*c);
        const double g = dt*(v[i]*(std::tan(d)/length-k[i]) - slope*d);
        const double a = .5*dt*v[i], b = .5*dt*slope;
        // Trapezoidal step, written explicitly as an affine transition.
        t.B[0] = a*b*f;
        t.B[1] = b*f;
        t.B[2] = f;
        t.B[3] = 1.;
        if (i == 0) {
            t.b[2] = e * initial[2];
            t.b[1] = initial[1] + b*(1+e)*initial[2] + g;
            t.b[0] = initial[0] + a*(initial[1]+t.b[1]);
            t.b[4] = prev;
        } else {
            t.A[0] = t.A[6] = 1.;
            t.A[5] = 2*a;
            t.A[10] = a*b*(1+e);
            t.A[11] = b*(1+e);
            t.A[12] = e;
            t.A[19] = 1.; // x_next[4] = x[3]
            t.b[0] = a*g;
            t.b[1] = g;
        }
        // Tracking cost lives on the next state, including the terminal yaw.
        h.s[i+1].Q[0] = 1.;
        h.s[i+1].Q[6] = .3*v[i]*v[i] + (i == 49 ? .1 : 0.);
        const double raw = std::atan(length*smooth_k[i]);
        const double ref = std::abs(raw) < .5*rad ? 0. : raw;
        t.R = 1. + .25*v[i]*v[i];
        t.r = -t.R*ref;
        t.offset = .5*t.R*ref*ref;

        if (i == 0) {
            // (u0 - 2 previous + older)/cp^2; history is exogenous.
            const double w = accel / (cp*cp*cp*cp), hist = older-2*prev;
            t.R += w;
            t.r += w*hist;
            t.offset += .5*w*hist*hist;
        } else {
            // No jerk term between previous and u0. The first jerk uses v0.
            const double speed = v[i-1]/dt, j = .1*speed*speed;
            const double du = 1./(dt*dt), old = i == 1 ? 1./(dt*cp) : du;
            const double last = -du-old;
            t.R += j + accel*du*du;
            t.S[3] = -j + accel*du*last;
            t.S[4] = accel*du*old;
            t.Q[18] = j + accel*last*last;
            t.Q[19] = t.Q[23] = accel*old*last;
            t.Q[24] = accel*old*old;
        }

        const double curve = std::abs(k[i]);
        const double by_curve = 40. + 10.*std::clamp((curve-.001)/.001, 0., 1.)
                                    + 10.*std::clamp((curve-.002)/.008, 0., 1.);
        const double by_speed = std::clamp(80.-2.*v[i], 40., 60.);
        const double radius = (i == 0 ? cp : dt)*rad*std::min(by_curve, by_speed);
        t.lbu = -limit;
        t.ubu = limit;
        t.C[3] = i == 0 ? 0. : -1.;
        t.D = 1.;
        t.lg = (i == 0 ? prev : 0.) - radius;
        t.ug = (i == 0 ? prev : 0.) + radius;
    }
}

// Eliminate the dynamics, not the inputs. Input order u0..u49; constraint
// rows are all 50 input boxes followed by all 50 rates. The returned
// constant makes 0.5 U' P U + q' U + constant equal the sum of stage costs.
// P[50*50] and A[100*50] are dense column-major. q[50], l[100], u[100].
// Specialized for build(): where present, x_i[3]=u_{i-1} exactly.
inline double condense(const Horizon& h, double* P, double* q,
                       double* A, double* l, double* u) {
    constexpr int n = 50;
    std::fill_n(A, 100*n, 0.);
    // At the next state x, the remaining cost terms involving x are
    // 0.5 x' W x + x' (w + sum_{j>i} G[:,j] u_j). Propagate backwards.
    double W[5][5], w[5], G[5][n];
    for (int a=0; a<5; ++a) {
        w[a] = h.s[n].q[a];
        for (int b=0; b<5; ++b) W[a][b] = h.s[n].Q[a+5*b];
    }
    double constant = h.s[n].offset;
    for (int i=n-1; i>=0; --i) {
        const Stage& t = h.s[i];
        A[100*i+i] = 1.;
        A[100*i+n+i] = t.D;
        if (i) A[100*(i-1)+n+i] = t.C[3];
        l[i] = t.lbu; u[i] = t.ubu;
        l[n+i] = t.lg; u[n+i] = t.ug;
        double V[5][5], wb[5], wbias[5];
        double r = t.r, R = t.R;
        constant += t.offset;
        for (int a=0; a<5; ++a) {
            double v = 0., z = 0.;
            for (int b=0; b<5; ++b) {
                v += W[a][b]*t.B[b];
                z += W[a][b]*t.b[b];
            }
            wb[a] = v;
            wbias[a] = w[a]+z;
            constant += t.b[a]*(w[a]+.5*z);
            R += t.B[a]*v;
            r += t.B[a]*wbias[a];
            for (int j=0; j<5; ++j) {
                double sum = 0.;
                for (int b=0; b<5; ++b) sum += W[a][b]*t.A[b+5*j];
                V[a][j] = sum;
            }
        }
        P[n*i+i] = R;
        q[i] = r;
        for (int j=i+1; j<n; ++j) {
            double mixed = 0., linear = 0.;
            for (int a=0; a<5; ++a) {
                mixed += t.B[a]*G[a][j];
                linear += t.b[a]*G[a][j];
            }
            P[n*i+j] = P[n*j+i] = mixed;
            q[j] += linear;
            // Sparse A' G, with x_i[4] affecting only the local cost.
            G[2][j] = t.A[10]*G[0][j] + t.A[11]*G[1][j] + t.A[12]*G[2][j];
            G[1][j] += t.A[5]*G[0][j];
            G[3][j] = G[4][j];
            G[4][j] = 0.;
        }
        if (i == 0) break;
        for (int a=0; a<5; ++a) {
            G[a][i] = t.S[a];
            w[a] = t.q[a];
            for (int b=0; b<5; ++b) {
                G[a][i] += t.A[b+5*a]*wb[b];
                w[a] += t.A[b+5*a]*wbias[b];
            }
            for (int j=0; j<5; ++j) {
                double sum = t.Q[a+5*j];
                for (int b=0; b<5; ++b) sum += t.A[b+5*a]*V[b][j];
                W[a][j] = sum;
            }
        }
    }
    return constant;
}

// The signed upper-positive multipliers correspond to the original [I; D]
// rows. The lower/upper arrays are in stage order as extracted by the caller.
inline void signed_duals(const double* lb, const double* ub,
                         const double* lg, const double* ug, double* y) {
    for (int i=0; i<50; ++i) {
        y[i] = ub[i]-lb[i];
        y[50+i] = ug[i]-lg[i];
    }
}
} // namespace lateral

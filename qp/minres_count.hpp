// Private work instrumentation. All numbers retain binary64 precision.
// No clock or CPU timing enters this test.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <compare>
#include <cstdint>
#include <functional>
#include <type_traits>
#include <vector>
namespace probe {
using Count=std::uint64_t;
inline Count fp=0,index=0;
inline bool enabled=false;
struct Real {
    double x;
    constexpr Real(double v=0.):x(v){}
    constexpr explicit operator bool() const {return x!=0.;}
    explicit operator std::uint64_t() const {return std::uint64_t(x);}
    static constexpr void charge() {if (!std::is_constant_evaluated()) ++fp;}
    friend constexpr Real operator+(Real a,Real b) {charge();return a.x+b.x;}
    friend constexpr Real operator-(Real a,Real b) {charge();return a.x-b.x;}
    friend constexpr Real operator*(Real a,Real b) {charge();return a.x*b.x;}
    friend constexpr Real operator/(Real a,Real b) {charge();return a.x/b.x;}
    friend constexpr Real operator-(Real a) {charge();return -a.x;}
    friend constexpr bool operator==(Real a,Real b) {charge();return a.x==b.x;}
    friend constexpr auto operator<=>(Real a,Real b) {charge();return a.x<=>b.x;}
    Real& operator++(){return *this+=1.;}
    Real& operator+=(Real v){return *this=*this+v;}
    Real& operator-=(Real v){return *this=*this-v;}
    Real& operator*=(Real v){return *this=*this*v;}
    Real& operator/=(Real v){return *this=*this/v;}
};
using std::abs;
inline Real abs(Real v) {++fp;return std::abs(v.x);}
inline Real sqrt(Real v) {++fp;return std::sqrt(v.x);}
inline Real round(Real v) {++fp;return std::round(v.x);}
inline bool isfinite(Real v) {++fp;return std::isfinite(v.x);}
inline Real fma(Real x,Real y,Real z) {fp+=2;return std::fma(x.x,y.x,z.x);}
inline Real copysign(Real x,Real y) {++fp;return std::copysign(x.x,y.x);}
inline Real hypot(Real x,Real y) {++fp;return std::hypot(x.x,y.x);}
inline Real frexp(Real v,int* e) {++fp;return std::frexp(v.x,e);}
inline int ilogb(Real v) {++fp;return std::ilogb(v.x);}
inline Real scalbn(Real v,int e) {++fp;return std::scalbn(v.x,e);}
inline size_t hash(Real v) {return std::hash<double>{}(v.x);}
struct Visit {
    int call=0,round=0,face=0,limit=0,terms=0,slots=0,peak=0,square=0;
    int steps=0;
    const char* route="ordinary";
    const char* outcome="abort";
    Count begin=0,prior=0,arithmetic=0,surcharge=0,construction=0,tri=0;
    double condition=0.,initial=0.,final=0.;
};
inline std::vector<Visit> visits;
inline void reset(bool active) {fp=index=0;enabled=active;visits.clear();}
struct Ticket {
    Visit& log;
    int start;
    const int& now;
    Ticket(int correction,int retry,const int& k):log(visits.emplace_back()),start(k),now(k) {
        log.call=correction;log.round=retry;log.begin=fp;log.prior=index;
    }
    ~Ticket() {
        log.arithmetic=fp-log.begin; log.surcharge=index-log.prior;
        log.steps=now-start;
    }
};
} // namespace probe

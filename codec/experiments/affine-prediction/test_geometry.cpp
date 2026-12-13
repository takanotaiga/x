// Check the fixed-point mesh using closed-form cases independent of motion search.
#define main gaf_cli_main
#include "gaf.cpp"
#undef main

int main() {
    using namespace gale;
    field::Grid g(64,48);
    g.knots={{0,0},{1,-1},{-1,1},{0,0}};
    require(g.get(256,0)==Vec{1,-1} && g.get(0,256)==Vec{-1,1},"signed halfway");
    require(g.get(255,0)==Vec{} && g.get(256,256)==Vec{},"rounding and diagonal");
    g.knots={{0,0},{512,0},{0,512},{512,512}};
    require(g.get(71,21)==Vec{71,21} && g.get(17,233)==Vec{17,233},"affine identity");
    field::Grid seam(258,258);
    for(int j=0;j<3;++j) for(int i=0;i<3;++i) seam.knots.push_back({512*i,-512*j});
    require(seam.get(512,512)==Vec{512,-512} && seam.get(514,511)==Vec{514,-511},
            "cell seam");
    Picture src(64,48), dst(64,48);
    for(int p=0;p<3;++p) {
        auto& plane=src.p[p];
        for(int y=0;y<plane.h;++y) for(int x=0;x<plane.w;++x)
            plane.row(y)[x]=Byte((17*x+31*y+23*p+7*x*y)&255);
    }
    for(int dx:{0,8,-8,16,-16,16384,-16384}) {
        g.knots.assign(g.full(),Vec{dx,0});
        require(g.zero()==(dx==0),"zero detection");
        g.warp(dst,src);
        for(int p=0;p<3;++p) {
            auto& a=src.p[p];
            for(int y=0;y<a.h;++y) for(int x=0;x<a.w;++x) {
                int want;
                if(p && std::abs(dx)==8) {
                    // Chroma shifts by exactly half a sample here.
                    int k=x-int(dx<0);
                    auto u=[&](int delta){return int(a.sample(k+delta,y));};
                    int value=3*(u(-2)+u(3))-17*(u(-1)+u(2))+78*(u(0)+u(1));
                    want=clamp((value+64)>>7,0,255);
                } else want=a.sample(x+dx/(p?16:8),y);
                require(dst.p[p].row(y)[x]==want,"integer and half-sample warp");
            }
        }
    }
    std::cout<<"Grid rounding, seam, phase, border and extreme-offset tests passed\n";
}


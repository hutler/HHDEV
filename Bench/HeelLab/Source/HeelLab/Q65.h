#pragma once
#include "HHFit.h"
#include <algorithm>
#include <vector>

// Q65 fixture only. Authored sections are in shoe space, independent of JSON targets.
namespace q65 {
using namespace hh;
inline constexpr const char* Models[]={"bare@1","shoe.flat@1","shoe.pump@2","shoe.platform@1"};
inline constexpr double Heights[]={65,85,145,195};

inline Rig reference(Rig source) {
    source.id="test.human@1";
    for(int j=Pelvis;j<Count;++j) source.rest[j].p.z+=65-source.ankleZ;
    for(int s=0;s<2;++s) {
        const int a=hip(s)+2;
        auto& p=source.rest;
        // Correct the forefoot around the ankle. Preserve ankle-to-ball length.
        V v=p[a+1].p-p[a].p;
        double angle=std::atan2(v.z,v.x)+std::asin(43/std::hypot(v.x,v.z));
        rotateChain(p,a,a+1,Q::turn({0,1,0},angle/Rad));
    }
    return source;
}
inline Profile bare() {
    Profile p;
    p.id="barefoot"; p.revision=1; p.rig="test.human@1"; p.model=Models[0]; p.flexible=true;
    for(auto& d:p.leg) d={65,0,0,{{{-25,0,0},{130,0,0},{195,0,7}}}};
    return p;
}
inline Pose control(const Rig& r,double amount) {
    Pose p=r.rest;
    for(int s=0;s<2;++s) {
        int h=hip(s);
        rotateChain(p,h,h+3,Q::turn({0,1,0},-32*amount));
        rotateChain(p,h+1,h+3,Q::turn({0,1,0},65*amount));
        rotateChain(p,h+2,h+3,Q::turn({0,1,0},-20*amount));
        rotateChain(p,h+3,h+3,Q::turn({0,1,0},12*amount));
    }
    return p;
}

struct Vertex {
    Mount m0,m1;
    double blend;
    V pos(const Pose& p) const { return m0.world(p)*(1-blend)+m1.world(p)*blend; }
};
struct Part {
    std::vector<Vertex> vertices;
    std::vector<int> faces;
    uint32_t color=0,region=0;
    bool sole=false,rigid=false;
    void tri(int a,int b,int c) { faces.insert(faces.end(),{a,b,c}); }
};
struct Section { double x,w,low,high; };
struct Ring { double z,x,rx,ry; };
struct Mesh {
    static constexpr int N=24;
    std::vector<Part> parts;
    int side=0;
    // Index into physical mesh, not a duplicate copy of profile marker coordinates.
    struct Point { int part=-1,vertex=0; };
    Point pins[5];
    V marker(int i,const Pose& p) const {
        const auto& key=pins[i];
        return parts[key.part].vertices[key.vertex].pos(p);
    }
    static void cap(Part& part,int start,int center,bool reverse) {
        for(int j=0;j<N;++j) {
            int a=start+j,b=start+(j+1)%N;
            if(reverse) std::swap(a,b);
            part.tri(center,a,b);
        }
    }
    static void join(Part& part,int start) {
        for(int j=0;j<N;++j) {
            int a=start+j,b=start+(j+1)%N;
            part.tri(a,b,b+N); part.tri(a,b+N,a+N);
        }
    }
    Mesh(const Fit& fit,int leg,int model):side(leg) {
        const Pose& pose=fit.calibrated;
        const int a=hip(side)+2;
        const double z=fit.profile.leg[side].ankleZ;
        V origin=pose[a].p; origin.z=0;
        auto vertex=[&](Part& part,V point,int u,int v,double w) {
            V world=origin+point;
            part.vertices.push_back({{u,pose[u].local(world)},{v,pose[v].local(world)},w});
        };
        auto vertical=[&](uint32_t color,uint32_t region,std::initializer_list<Ring> rows,bool spike) {
            Part& part=parts.emplace_back();
            part.color=color; part.region=region; part.rigid=spike; part.sole=spike;
            auto emit=[&](V v) {
                if(spike) vertex(part,v,a,a,0);
                else vertex(part,v,a,a-1,std::clamp((v.z-z+12.)/68.,0.,1.));
            };
            for(auto row:rows) {
                int start=int(part.vertices.size());
                for(int i=0;i<N;++i) {
                    double phi=i*(2*std::numbers::pi/N);
                    emit({row.x+row.rx*std::cos(phi),row.ry*std::sin(phi),row.z});
                }
                if(start) join(part,start-N);
            }
            const Ring& first=*rows.begin();
            const Ring& last=*(rows.end()-1);
            int n=int(part.vertices.size());
            emit({first.x,0,first.z}); emit({last.x,0,last.z});
            cap(part,0,n,true); cap(part,n-N,n+1,false);
            if(spike) pins[0]={int(parts.size())-1,n};
        };
        // A continuous calf and ankle sleeve; blend from the foot to the shin near the pivot.
        vertical(0xd8b394,Ankle,{{z-28,-5,21,24},{z-7,-3,29,30},{z+7,-2,31,31},
            {z+30,-2,29,27},{z+68,-4,30,27},{z+117,-7,34,32},{z+140,-9,36,33}},false);
        if(model==5) {
            // End the covered region just inside the cuff. The upper calf
            // remains visible and is independently maskable by clothing.
            vertical(0xd8b394,CalfLow,{{z+140,-9,36,33},{z+192,-13,46,43},{z+233,-15,54,49},
                {z+273,-14,57,51},{z+315,-9,54,50}},false);
            vertical(0xd8b394,CalfHigh,{{z+315,-9,54,50},{z+370,3,46,44},{z+420,15,46,44}},false);
        } else {
            vertical(0xd8b394,CalfLow,{{z+140,-9,36,33},{z+192,-13,46,43},{z+233,-15,54,49},
                {z+273,-14,57,51},{z+315,-9,54,50},{z+370,3,46,44},{z+420,15,46,44}},false);
        }

        // Separate closed surfaces for the outsole and upper. Rings go from heel to toe.
        auto loft=[&](uint32_t color,uint32_t region,const std::vector<Section>& rows,bool sole,bool flexible) {
            Part& part=parts.emplace_back();
            part.color=color; part.region=region; part.sole=sole; part.rigid=!flexible;
            auto emit=[&](V v) {
                double w=flexible?std::clamp((v.x-130.)/38.,0.,1.):0.;
                vertex(part,v,a,a+1,w);
            };
            for(auto row:rows) {
                int start=int(part.vertices.size());
                const double half=(row.high-row.low)*.5;
                const auto curve=[](double t,double e){return std::copysign(std::pow(std::abs(t),e),t);};
                for(int j=0;j<N;++j) {
                    double phi=j*2*std::numbers::pi/N;
                    double y=curve(std::sin(phi),sole?.55:.86)*row.w;
                    double h=(j==0)?row.low:row.low+half*(1-curve(std::cos(phi),sole?.40:.84));
                    if(sole && model==1 && row.x==130 && (j==2 || j==N-2)) {
                        y=j==2?32.:-32.;
                        h=0;
                        pins[(side==0)==(j==2)?4:3]={int(parts.size())-1,start+j};
                    }
                    if(sole && model==1 && row.x==130 && (j==1 || j==N-1)) h=0;
                    emit({row.x,y,h});
                }
                if(start) join(part,start-N);
                if(sole) {
                    int key=row.x==-25?0:row.x==130?1:row.x==195?2:-1;
                    if(key>=0) pins[key]={int(parts.size())-1,start};
                }
            }
            int n=int(part.vertices.size());
            for(auto row:{rows.front(),rows.back()}) emit({row.x,0,(row.low+row.high)*.5});
            cap(part,0,n,true); cap(part,n-N,n+1,false);
        };
        if(!model) {
            loft(0xd8b394,Heel,{{-54,5,21,48},{-49,22,6,63},{-39,31,1,75},{-25,35,0,80},{0,36,1,83}},true,false);
            loft(0xd8b394,Forefoot,{{0,36,1,83},{29,35,7,76},{60,36,11,62},{95,41,4,50},{130,47,0,41}},true,false);
            loft(0xd8b394,Toes,{{130,47,0,41},{157,44,1,34},{180,34,3,27},{191,20,5,23},{195,5,7,17}},true,fit.profile.flexible);
            return;
        }
        const double offset=model==3?50.:0.;
        const bool flat=model==1;
        const uint32_t shades[]={0,0x3162a3,0xa72542,0x007673,0x753a22,0x29354a,0x176659,0xd8b394,0x713675};
        const uint32_t shade=shades[model];
        const double extra=model==8?fit.profile.rear-100:0;
        std::vector<Section> rows=flat?
            std::vector<Section>{{-57,6,5,22},{-50,26,1,21},{-25,39,0,20},{7,40,0,20},
                {45,38,2,20},{86,43,1,20},{130,50,0,20},{164,45,1,21},{186,31,4,23},{195,7,7,23}}:
            std::vector<Section>{{-57,6,103,112},{-51,25,97,108},{-25,38,94,105},{0,39,88,98},
                {25,37,71,81},{53,36,43,53},{78,39,19,29},{105,45,4,13},{130,48,0,9},
                {157,42,1,10},{182,24,4,13},{195,4,7,15}};
        std::vector<Section> upper,trim;
        const double flatTop[]={39,70,94,99,88,71,60,54,42,29};
        const double pumpTop[]={137,159,166,158,138,102,70,53,48,42,30,18};
        int k=0;
        for(auto& row:rows) {
            double arch=extra*std::clamp((115-row.x)/110.,0.,1.);
            row.low+=arch;row.high+=arch;
            if(model==6 && row.x<130)row.low=row.x< -25?3.:0.;
            row.high+=offset;
            if(row.x<=53) row.low+=offset;
            else if(row.x==78) row.low+=offset*.65;
            else if(row.x==105) row.low+=offset*.15;
            double top=(flat?flatTop[k]:pumpTop[k])+offset+arch;
            trim.push_back({row.x,row.w+.4,row.high-3,row.high+.5});
            upper.push_back({row.x,row.w-.8,row.high-2.5,top});
            ++k;
        }
        const bool bend=fit.profile.flexible;
        loft(model==6?0xaf7944:0x334155,0,rows,true,bend);
        loft(0xd8a458,0,trim,false,bend);
        loft(shade,0,upper,false,bend);
        if(model==4 || model==5) {
            double cuff=model==4?144.:322.;
            double radius=model==4?41.:59.;
            vertical(shade,0,{{z-38,1,41,43},{z-4,0,39,39},{z+40,-3,36,33},
                {z+cuff-8,-10,radius,radius},{z+cuff,-10,radius+2,radius+2}},false);
            vertical(0xcd9759,0,{{z+cuff-12,-10,radius+2,radius+2},{z+cuff-6,-10,radius+3,radius+3}},false);
        }
        if(model==7) {
            // Separate solid bands over the fitted skin. Open toe and instep.
            loft(0x176585,0,{{-47,32,104,161},{-34,40,101,171},{-26,41,101,171}},false,false);
            loft(0x176585,0,{{39,40,58,125},{51,40,49,111},{60,40,42,99}},false,false);
            loft(0x176585,0,{{120,52,7,59},{134,52,6,58},{142,50,6,55}},false,false);
            vertical(0x176585,0,{{z+18,-2,34,34},{z+34,-2,34,34}},false);
        }
        if(!flat && model!=6) {
            double h=offset+extra;
            vertical(0x425369,0,{{0,-25,5,6},{6,-25,5,6},{60+h,-26,6,7},
                {78+h,-26,9,10},{89+h,-25,16,16},{97+h,-24,24,24}},true);
        }
    }
};
} // namespace q65

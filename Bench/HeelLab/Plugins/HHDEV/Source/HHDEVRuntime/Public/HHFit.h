#pragma once

// Scene-independent C++20. Component-space poses, right handed, millimetres.
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <utility>

namespace hh {
constexpr double Rad = std::numbers::pi / 180.;
struct V {
    double x=0, y=0, z=0;
    V operator+(V b) const { return {x+b.x,y+b.y,z+b.z}; }
    V operator-(V b) const { return {x-b.x,y-b.y,z-b.z}; }
    V operator*(double k) const { return {x*k,y*k,z*k}; }
    double dot(V b) const { return x*b.x+y*b.y+z*b.z; }
    V cross(V b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
    double size() const { return std::sqrt(dot(*this)); }
    V unit() const { double n=size(); return n>1.e-10 ? *this*(1/n) : V{}; }
    bool finite() const { return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z); }
};
struct Q {
    double x=0,y=0,z=0,w=1;
    static Q turn(V axis,double deg) {
        V v=axis.unit()*std::sin(deg*Rad/2);
        return {v.x,v.y,v.z,std::cos(deg*Rad/2)};
    }
    V apply(V v) const {
        V a{x,y,z};
        return v+a.cross(v*w+a.cross(v))*2;
    }
    Q inverse() const { return {-x,-y,-z,w}; }
    Q operator*(Q b) const {
        V a{x,y,z}, c{b.x,b.y,b.z}, r=a*b.w+c*w+a.cross(c);
        return {r.x,r.y,r.z,w*b.w-a.dot(c)};
    }
    bool valid() const { return std::abs(x*x+y*y+z*z+w*w-1)<1.e-5; }
};
struct Transform {
    V p;
    Q q;
    V point(V v) const { return p+q.apply(v); }
    V local(V v) const { return q.inverse().apply(v-p); }
};
inline V fromUE(V cm) { return {10*cm.x,-10*cm.y,10*cm.z}; }
inline V toUE(V mm) { return {.1*mm.x,-.1*mm.y,.1*mm.z}; }
// Reflection S R S. The vector part of a quaternion is axial.
inline Q reflect(Q q) { return {-q.x,q.y,-q.z,q.w}; }
inline double estimate(double rear,double front,double run) { return std::atan2(rear-front,run)/Rad; }
inline double lift(double ankle,double base) { return ankle-base; }

enum Joint { Root, Pelvis, HipL, KneeL, AnkleL, ToeL, HipR, KneeR, AnkleR, ToeR, Count };
inline constexpr int Parents[Count]={-1,Root,Pelvis,HipL,KneeL,AnkleL,Pelvis,HipR,KneeR,AnkleR};
inline constexpr int hip(int side) { return HipL+4*side; }
using Pose=std::array<Transform,Count>;
using Mask=std::array<uint32_t,2>;
enum Region : uint32_t { Toes=1, Forefoot=2, Heel=4, Ankle=8, CalfLow=16, CalfHigh=32 };
struct Rig {
    std::string id;
    Pose rest{};
    std::array<int,Count> index{},parent{};
    V scale{1,1,1};
    std::array<V,2> footAxis{},toeAxis{},pole{};
    double minPitch=-25,maxPitch=55,minToe=-55,maxToe=30;
    double ankleZ=0;
};
inline std::string validate(Rig& r, const std::string& revision) {
    if (r.id.empty() || r.id!=revision) return "rig.revision";
    if (!r.scale.finite() || r.scale.x<=0 || r.scale.x!=r.scale.y || r.scale.x!=r.scale.z)
        return "rig.scale";
    for (int j=0;j<Count;++j) {
        if (r.index[j]<0 || r.parent[j]!=(j==Root?-1:r.index[Parents[j]])) return "rig.hierarchy";
        for (int k=0;k<j;++k) if (r.index[j]==r.index[k]) return "rig.duplicate";
        if (!r.rest[j].p.finite() || !r.rest[j].q.valid()) return "rig.transform";
        if (j>=HipL && (r.rest[j].p-r.rest[Parents[j]].p).size()<1.e-4) return "rig.length";
    }
    for (int s=0;s<2;++s) {
        int h=hip(s);
        const auto& p=r.rest;
        V line=(p[h+2].p-p[h].p).unit(), knee=p[h+1].p-p[h].p;
        r.pole[s]=(knee-line*knee.dot(line)).unit();
        if (r.pole[s].size()<0.5) r.pole[s]={1,0,0};
        r.footAxis[s]=p[h+2].q.inverse().apply({0,1,0});
        r.toeAxis[s]=p[h+3].q.inverse().apply({0,1,0});
    }
    r.ankleZ=(r.rest[AnkleL].p.z+r.rest[AnkleR].p.z)*.5;
    if (std::abs(r.rest[AnkleL].p.z-r.rest[AnkleR].p.z)>0.1 || r.ankleZ<=0) return "rig.ankleZ";
    return {};
}

struct Side {
    double ankleZ=0,pitch=0,toe=0;
    std::array<V,5> markers{}; // H, B, T, Bi, Bo in shoe space
    int count=3;
};
struct Profile {
    std::string id,model,rig,type,sound;
    int revision=0;
    bool flexible=false,requiresToes=false;
    double rear=0,front=0,run=0,style=0;
    uint32_t hide=0;
    Side leg[2]{};
};
struct Mount {
    int bone=0;
    V local;
    V world(const Pose& p) const { return p[bone].point(local); }
};
struct Fit {
    Profile profile;
    Pose reference{};
    Pose calibrated{};
    Mount markers[2][5]{};
    double rise=0;
};
inline void rotateChain(Pose& p,int start,int end,Q rotation) {
    const V pivot=p[start].p;
    for (int i=start;i<=end;++i) {
        p[i].p=pivot+rotation.apply(p[i].p-pivot);
        p[i].q=rotation*p[i].q;
    }
}
inline Pose dress(const Rig& r,const Pose& base,const Profile& profile,double rise) {
    Pose p=base;
    for (int i=Pelvis;i<Count;++i) p[i].p.z+=rise;
    for (int s=0;s<2;++s) {
        int a=hip(s)+2;
        const Side& d=profile.leg[s];
        rotateChain(p,a,a+1,Q::turn(p[a].q.apply(r.footAxis[s]),d.pitch));
        rotateChain(p,a+1,a+1,Q::turn(p[a+1].q.apply(r.toeAxis[s]),d.toe));
    }
    return p;
}
inline std::string calibrate(const Rig& r,const Profile& profile,Fit& out) {
    if (profile.rig!=r.id) return "rig";
    if (profile.leg[0].ankleZ!=profile.leg[1].ankleZ) return "right.ankleZMm";
    for (int s=0;s<2;++s) {
        const auto& d=profile.leg[s];
        if (!(d.ankleZ>0 && std::isfinite(d.ankleZ))) return s?"right.ankleZMm":"left.ankleZMm";
        if (!(d.pitch>=r.minPitch && d.pitch<=r.maxPitch)) return s?"right.footPitchDeg":"left.footPitchDeg";
        if (!(d.toe>=r.minToe && d.toe<=r.maxToe)) return s?"right.toePitchDeg":"left.toePitchDeg";
        if (d.count!=3 && d.count!=5) return "markers";
    }
    Fit fit;
    fit.profile=profile;
    fit.reference=r.rest;
    fit.rise=lift(profile.leg[0].ankleZ,r.ankleZ);
    fit.calibrated=dress(r,r.rest,profile,fit.rise);
    for (int s=0;s<2;++s) {
        int a=hip(s)+2;
        V origin=fit.calibrated[a].p;
        origin.z=0;
        for (int i=0;i<profile.leg[s].count;++i) {
            int b=a+int(profile.flexible && i==2);
            const V pos=origin+profile.leg[s].markers[i];
            if (!pos.finite()) return "markers";
            fit.markers[s][i]={b,fit.calibrated[b].local(pos)};
        }
    }
    out=std::move(fit);
    return {};
}

class Character;
struct Frame {
    const Character* owner=nullptr;
    uint64_t id=0,epoch=0;
    Pose base{};
    Mask clothing{};
};
struct Probes { uint64_t id=0; }; // flat calibration requires no terrain queries
struct Result {
    const Character* owner=nullptr;
    uint64_t id=0,epoch=0;
    Pose pose{};
    Mask hidden{};
    std::string model,profile;
    int revision=0;
};
class Character {
    Rig rig;
    uint64_t epoch=0;
    Result visible{};
public:
    const Rig& skeleton() const { return rig; }
    const Result& current() const { return visible; }
    std::string BindRig(Rig input,const std::string& revision) {
        auto error=validate(input,revision);
        if (!error.empty()) return error;
        rig=std::move(input);
        ++epoch;
        visible={};
        visible.pose=rig.rest;
        return {};
    }
    Frame PrepareFrame(uint64_t id,const Pose& clean,Mask clothing={}) const {
        return {this,id,epoch,clean,clothing};
    }
    bool SolveFrame(const Frame& f,Probes probes,const Fit* fit,Result& dst) const {
        if (!epoch || f.owner!=this || f.epoch!=epoch || f.id!=probes.id || f.id<=visible.id) return false;
        for (const auto& t:f.base) if (!t.p.finite() || !t.q.valid()) return false;
        Result result;
        result.owner=this; result.id=f.id; result.epoch=epoch; result.hidden=f.clothing; result.pose=f.base;
        if (fit) {
            const auto& shoe=fit->profile;
            if (shoe.rig!=rig.id) return false;
            for(int j=0;j<Count;++j) {
                const auto& t=rig.rest[j];
                const auto& ref=fit->reference[j];
                if((t.p-ref.p).size()>1.e-6 || std::abs((t.q*ref.q.inverse()).w)<.999999) return false;
            }
            result.pose=dress(rig,f.base,shoe,fit->rise);
            result.profile=shoe.id; result.revision=shoe.revision; result.model=shoe.model;
            for (auto& mask:result.hidden) mask|=shoe.hide;
        }
        dst=std::move(result);
        return true;
    }
    bool CommitFrame(const Frame& f,Result result) {
        if (!epoch || f.owner!=this || result.owner!=this || f.id!=result.id ||
            f.epoch!=epoch || result.epoch!=epoch || result.id<=visible.id) return false;
        visible=std::move(result);
        return true;
    }
};
} // namespace hh

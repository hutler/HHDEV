#pragma once
#include "HHFit.h"
#include <algorithm>
#include <optional>

// Test observer: only sees sampled points and independent ground truth.
namespace heeltest {
using hh::V;
// Length alone misses a rotated attachment. Reconstruct the child from the
// parent's published transform and its bind-space socket, independently of IK.
inline constexpr double MaxBindingMm=0.1;
inline double bindingError(const hh::Rig& rig,const hh::Pose& pose) {
    double peak=0;
    for(int s=0;s<2;++s)for(int j=hh::hip(s);j<hh::hip(s)+2;++j) {
        const auto local=rig.rest[j].local(rig.rest[j+1].p);
        const auto error=pose[j].point(local)-pose[j+1].p;
        if(!pose[j].q.valid() || !error.finite())return INFINITY;
        peak=std::max(peak,error.size());
    }
    return peak;
}
struct Observation {
    double m1=0,m2=0,m3=0,m4=0,m5=0,m6=0;
    int m7=0;
    bool missed=false, interaction=false, contact=false;
    void segment(V a,V b,double length) {
        m3=std::max(m3,std::abs((b-a).size()/length-1.)*100);
    }
    void rigid(V a,V b,double length) { m5=std::max(m5,std::abs((b-a).size()-length)); }
    void target(V actual,V reference) { interaction=true; m4=std::max(m4,(actual-reference).size()); }
    void depth(V p,V plane,V normal) { m6=std::max(m6,(plane-p).dot(normal.unit())); }
    void revisions(int mesh,int pose,int mask) { m7=int(mesh!=pose || mesh!=mask); }
    bool pass(bool terrain=false,double tolerance=5) const {
        return !missed && m1<=(terrain?5:3) && m2<=5 && m3<=.1 && m4<=tolerance && m5<=1 &&
            m6<=(terrain?5:3) && m7==0;
    }
};
class Track {
    std::optional<V> origin;
    V previous;
    int version=0;
public:
    void sample(Observation& o,bool expected,bool actual,V measured,hh::Transform surface,V localTarget,V normal,int revision) {
        if(!expected) { origin.reset(); return; }
        if(!actual) { o.missed=true; return; }
        o.contact=true;
        const V p=surface.local(measured), n=normal.unit();
        o.m1=std::max(o.m1,std::abs((p-localTarget).dot(n)));
        auto drift=[&](V d) { o.m2=std::max(o.m2,(d-n*d.dot(n)).size()); };
        if(!origin) origin=p;
        else if(version!=revision) { drift(p-previous); origin=p; }
        drift(p-*origin);
        previous=p;
        version=revision;
    }
};
} // namespace heeltest

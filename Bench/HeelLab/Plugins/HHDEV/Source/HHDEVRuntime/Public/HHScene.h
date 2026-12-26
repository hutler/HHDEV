#pragma once
#include "HHFit.h"
#include <algorithm>
#include <string_view>

namespace hh::motion {
enum class Mode { Walk,Run,Air,Crouch,Cover,Seat,Vehicle,Button,Pair,Unknown };
enum class Effector { PelvisPoint,HandR,BallR };
struct Goal {
    std::string id;
    Effector bone=Effector::PelvisPoint;
    V marker;                 // local offset on the effector (B for BallR)
    Transform frame;
    V local;
    double weight=1,tolerance=5,start=0,end=1.e30;
    bool active(double t)const {return !id.empty() && weight>0 && start<=t && t<end;}
    V target()const {return frame.point(local);}
    bool valid()const {
        return marker.finite() && frame.p.finite() && frame.q.valid() && local.finite() &&
            weight>=0 && weight<=1 && tolerance>=0 && std::isfinite(tolerance) && start<=end;
    }
};
struct ArmRig {
    V spine,shoulder; // pelvis to upper spine, upper spine to right shoulder
    double upper=0,lower=0;
};
struct Context {
    Mode mode=Mode::Walk;
    double time=0,maxPelvisZ=1.e30; // controller ceiling/cover in world mm
    Goal seat,action;
    ArmRig arm;
    bool critical=false;
    bool seated()const {return (mode==Mode::Seat || mode==Mode::Vehicle) && seat.active(time);}
    bool valid()const {
        return std::isfinite(time) && std::isfinite(maxPelvisZ) && seat.valid() && action.valid() &&
            seat.bone==Effector::PelvisPoint && arm.spine.finite() && arm.shoulder.finite() &&
            std::isfinite(arm.upper) && std::isfinite(arm.lower) &&
            (!action.active(time) || (mode==Mode::Vehicle && action.bone==Effector::BallR) ||
             ((mode==Mode::Button || mode==Mode::Pair) && action.bone==Effector::HandR));
    }
};
struct Interaction {
    V spine,shoulder,elbow;
    Transform hand;
    double error=0;
    bool success=false;
    std::string failed;
    void measure(const Goal& goal,V point) {
        double d=(point-goal.target()).size();
        if(goal.weight>=1) {
            if(d>goal.tolerance && (failed.empty() || d>error))failed=goal.id;
            success=failed.empty();
            error=std::max(error,d);
        }
    }
};
// A bounded trunk pitch precedes a fixed-length analytical two-link arm.
// Hand axes follow the interaction frame, so the finger, not the wrist, hits the target.
inline void reachHand(const Context& ctx,V pelvis,Q heading,Interaction& result) {
    const auto& g=ctx.action;
    auto r=ctx.arm;
    V wrist=g.target()-g.frame.q.apply(g.marker);
    double a=r.upper,b=r.lower;
    if(a<=1 || b<=1) {result.failed=g.id;result.error=(wrist-pelvis).size();return;}
    double extension=(wrist-(pelvis+heading.apply(r.spine+r.shoulder))).size()-(a+b-1);
    double pitch=std::clamp(extension/std::max(1.,r.spine.z)/Rad,0.,20.);
    Q trunk=heading*Q::turn({0,1,0},pitch*g.weight);
    result.spine=pelvis+trunk.apply(r.spine);
    V shoulder=result.shoulder=result.spine+trunk.apply(r.shoulder);
    V d=(wrist-shoulder)*g.weight+heading.apply({0,0,-a-b+1})*(1-g.weight);
    double length=std::clamp(d.size(),std::abs(a-b)+.5,a+b-.5);
    V axis=d.size()>1.e-6?d.unit():V{1,0,0};
    V pole=heading.apply({0,-1,-1});
    V perp=pole-axis*pole.dot(axis);
    if(perp.size()<1.e-6)perp=axis.cross(heading.apply({1,0,0}));
    double along=(length*length+a*a-b*b)/(2*length);
    result.elbow=shoulder+axis*along+perp.unit()*std::sqrt(std::max(0.,a*a-along*along));
    result.hand={shoulder+axis*length,g.frame.q};
    result.measure(g,result.hand.point(g.marker));
}

struct StepSource {
    uint64_t cycle=0; // zero selects implicit cycles at each new stance
    bool useNotify=false,notify=false,split=false;
    double intensity=1;
};
struct FootContact {
    uint64_t characterId,frameId,cycleId;
    int side,marker;
    std::string_view profileId; // backed by the immutable shoe retained in Output
    std::string surfaceMaterial;
    V position;
    double intensity;
    std::string sound;
};
struct Events {
    std::array<FootContact,2> slots{};
    size_t count=0;
    void clear(){count=0;}
    void push_back(FootContact item){slots[count++]=std::move(item);}
    bool empty()const{return count==0;}
    size_t size()const{return count;}
    auto begin()const{return slots.begin();}
    auto end()const{return slots.begin()+count;}
    const FootContact& operator[](size_t i)const{return slots.at(i);}
};
struct StepGate {
    uint64_t cycle=0;
    unsigned emitted=0;
    bool stance=false,notify=false,split=false;
    bool accept(const StepSource& source,int pivot) {
        if(pivot<0){stance=false;return false;}
        if(!stance) {
            auto id=source.cycle?source.cycle:cycle+1;
            if(id>cycle){cycle=id;emitted=0;notify=source.useNotify;split=source.split;}
            stance=true;
        }
        if((source.cycle && source.cycle!=cycle) || (notify && !source.notify))return false;
        unsigned bit=split && pivot!=0?2u:1u;
        if(emitted&bit)return false;
        emitted|=bit;
        return true;
    }
};
struct SaveData {std::string profile,rig;int revision=0;double style=0;};
} // namespace hh::motion

#pragma once
#include "HHScene.h"
#include <algorithm>
#include <memory>
#include <vector>

// The game thread owns a Player. Workers deliver immutable resources by ticket.
// All positions below are world millimetres. Gameplay motion is read only.
namespace hh::motion {
using Weights=std::array<double,3>;
struct SupportPoint {
    Mount first,second;
    double blend=0;
    V at(const Pose& p) const {return first.world(p)*(1-blend)+second.world(p)*blend;}
};
struct Shoe {
    Fit fit;
    std::vector<SupportPoint> sole[2];
};
using Asset=std::shared_ptr<const Shoe>;
struct Source {
    Asset shoe;
    bool height=false,pitch=false,toe=false,style=false;
};
struct Signals {
    Weights curves{},controller{};
    bool authored=true,events=false;
};
enum class Detail { L0,L1,L2 };
struct Input {
    uint64_t id=0;
    double dt=0,style=0;
    Pose pose{};
    Q heading;
    Mask clothing{};
    Source source;
    Signals legs[2];
    bool teleport=false,deferred=false,air=false;
    Context scene;
    StepSource steps[2];
    uint64_t character=1;
    bool soundAvailable=true;
    Detail detail=Detail::L0;
    std::string clipMaterial;
    Detail level()const {
        return scene.action.active(scene.time) || scene.seated() ||
            (scene.mode!=Mode::Walk && scene.mode!=Mode::Run && scene.mode!=Mode::Air)
            ?Detail::L0:detail;
    }
    bool flying()const {return air || scene.mode==Mode::Air;}
    bool defer()const {return deferred || scene.mode==Mode::Unknown || (scene.mode==Mode::Pair && scene.critical);}
};
struct Hit {
    uint64_t surface=0;
    Transform transform;
    V point,normal;
    std::string material;
    bool moving=false,allowed=true;
    V halfBox;
    bool valid(double slope=45)const {
        return surface && allowed && normal.z>=std::cos(slope*Rad)-1.e-7 &&
            std::abs(normal.size()-1)<1.e-5 && point.finite() && transform.p.finite() && transform.q.valid();
    }
    bool spans(V v)const {
        if(halfBox.x<=0)return true;
        auto p=transform.local(v-normal*(v-point).dot(normal));
        return std::abs(p.x)<=halfBox.x+.001 && std::abs(p.y)<=halfBox.y+.001;
    }
};
inline bool compatiblePlane(const Hit& a,const Hit& b) {
    V d=a.point-b.point;
    return (a.surface==b.surface || (!a.moving && !b.moving)) &&
        a.normal.dot(b.normal)>=std::cos(15*Rad)-1.e-7 &&
        std::abs(d.dot(a.normal))<=10 && std::abs(d.dot(b.normal))<=10;
}
struct Ground {
    uint64_t id=0;
    Hit hit[2][5];
};
struct Config {
    double engage=.8,release=.2,close=8,speed=80,dwell=.030,far=20;
    double reserve=.5,minPelvis=-450,maxPelvis=150,styleSeconds=.15;
    double minKneeDeg=1,maxKneeDeg=155;
    double up=250,down=350,maxSlope=45;
};
enum Phase { Swing,Rear,Full,Forefoot,Partial };
enum class State { Loading,AlreadyActive,Disabled };
enum class Event { None,EquipApplied,EquipFailed };
struct Contact {
    uint64_t surface=0;
    V local;
    Q heading;
    int pivot=-1;
    Phase phase=Swing;
    bool down[3]{};
    double elapsed[3]{},gap[3]{};
    bool sampled[3]{};
    uint64_t sampleSurface[3]{};
};
class Player;
struct Plan {
    const Player* owner=nullptr;
    uint64_t generation=0;
    Asset shoe;
    Pose pose{};
    uint64_t id=0,ticket=0;
    double style=0;
    bool skipGround=false;
    Detail level=Detail::L0;
    int probes(int s)const {return skipGround?0:level==Detail::L1?2:shoe->fit.profile.leg[s].count;}
    V marker(int s,int j)const {return shoe->fit.markers[s][j].world(pose);}
};
struct Output {
    Asset shoe;
    Pose pose{};
    Mask hidden{};
    Contact foot[2];
    uint64_t id=0,ticket=0;
    double style=0,offset=0,residual=0;
    bool limited=false;
    Event event=Event::None;
    std::string reason;
    V target[2]{};
    Interaction interaction;
    Events events;
    Detail level=Detail::L0;
    bool deferred=false;
};
inline Q between(V u,V v) {
    u=u.unit(); v=v.unit();
    auto axis=u.cross(v);
    if(axis.size()<1.e-9) return u.dot(v)>0?Q{}:Q::turn(u.cross(std::abs(u.x)<.8?V{1,0,0}:V{0,1,0}),180);
    return Q::turn(axis,std::atan2(axis.size(),u.dot(v))/Rad);
}
// Right multiplication by inverse(source local correction) * target local correction.
// Corrections of each joint share its calibrated axis.
inline Pose adjust(const Rig& r,const Input& f,const Fit& dest,double posture) {
    Pose p=f.pose;
    const auto& src=f.source;
    const double dz=dest.rise-(src.height?src.shoe->fit.rise:0.);
    for(int j=Pelvis;j<Count;++j) p[j].p.z+=dz;
    for(int s=0;s<2;++s) {
        const auto& d=dest.profile.leg[s];
        int a=hip(s)+2;
        double foot=d.pitch-(src.pitch?src.shoe->fit.profile.leg[s].pitch:0.);
        double toe=d.toe-(src.toe?src.shoe->fit.profile.leg[s].toe:0.);
        rotateChain(p,a,a+1,Q::turn(p[a].q.apply(r.footAxis[s]),foot));
        rotateChain(p,a+1,a+1,Q::turn(p[a+1].q.apply(r.toeAxis[s]),toe));
    }
    const double style=posture-(src.style?src.shoe->fit.profile.style:0.);
    p[Pelvis].q=Q::turn(f.heading.apply({0,1,0}),style*8)*p[Pelvis].q;
    return p;
}
inline void classify(Contact& c,const Signals& sig,const Plan& plan,const Ground& g,
                     int s,double dt,const Config& cfg) {
    for(int j=0;j<3;++j) {
        const Hit& h=g.hit[s][j];
        if(!h.valid(cfg.maxSlope)) {c.down[j]=c.sampled[j]=false;c.elapsed[j]=0;continue;}
        if(c.sampleSurface[j]!=h.surface) {
            c.sampleSurface[j]=h.surface;c.sampled[j]=c.down[j]=false;c.elapsed[j]=0;
        }
        double gap=(plan.marker(s,j)-h.point).dot(h.normal);
        if(sig.authored || sig.events) {
            double w=(sig.authored?sig.curves:sig.controller)[j];
            c.down[j]=c.down[j]?w>=cfg.release:w>=cfg.engage;
            c.elapsed[j]=0;
        } else {
            // A turned-up toe in a planted stance is not a toe-off.
            const bool slow=c.sampled[j] && std::abs(gap-c.gap[j])<=dt*cfg.speed &&
                !(j==2 && c.down[1] && gap>1.);
            c.elapsed[j]=slow && std::abs(gap)<=cfg.close?c.elapsed[j]+dt:0;
            if(gap>cfg.far || (j==2 && c.down[1] && gap>1.)) c.down[j]=false;
            else if(c.elapsed[j]>=cfg.dwell) c.down[j]=true;
        }
        c.gap[j]=gap; c.sampled[j]=true;
    }
    bool h=c.down[0],b=c.down[1];
    c.phase=h?(b?Full:Rear):(b||c.down[2]?Forefoot:Swing);
    c.pivot=h?(b && c.pivot==1?1:0):b?1:c.down[2]?2:-1;
    auto* hits=g.hit[s];
    if((h || b) && (!hits[0].valid(cfg.maxSlope) || !hits[1].valid(cfg.maxSlope) ||
                    !compatiblePlane(hits[0],hits[1]))) {
        auto w=sig.authored?sig.curves:sig.controller;
        bool front=b && (!h || w[1]>w[0] || (w[1]==w[0] && hits[1].point.z>=hits[0].point.z));
        c.pivot=front?1:0;c.phase=Partial;
        for(int j=0;j<3;++j)c.down[j]=j==c.pivot;
    }
}

inline Q planeFrame(const Hit* hits,int pivot,Q yaw,double slope) {
    const auto& base=hits[pivot];
    V normal=base.normal;
    auto same=[&](int j){return hits[j].valid(slope) && compatiblePlane(base,hits[j]);};
    V forward=yaw.apply({1,0,0});
    if(same(0) && same(1) && compatiblePlane(hits[0],hits[1])) {
        V run=(hits[1].point-hits[0].point).unit();
        if(run.dot(forward)>.5)normal=(normal-run*normal.dot(run)).unit();
    }
    if(same(3) && same(4) && compatiblePlane(hits[3],hits[4])) {
        V lateral=(hits[3].point-hits[4].point).unit();
        normal=(normal-lateral*normal.dot(lateral)).unit();
    }
    if(normal.z<std::cos(slope*Rad))normal=base.normal;
    Q tilt=between({0,0,1},normal);
    return between(tilt.apply(forward),forward-normal*normal.dot(forward))*tilt*yaw;
}

struct Interval { double low,high; };
inline Interval legRange(double a,double b,const Config& cfg) {
    auto distance=[&](double angle) {
        return std::sqrt(std::max(0.,a*a+b*b+2*a*b*std::cos(angle*Rad)));
    };
    return {std::max(std::abs(a-b)+cfg.reserve,distance(cfg.maxKneeDeg)),
            std::min(a+b-cfg.reserve,distance(cfg.minKneeDeg))};
}
inline Interval reach(V hipPos,V goal,double l1,double l2,const Config& cfg) {
    V d=hipPos-goal;
    double xy=d.x*d.x+d.y*d.y;
    auto [lo,hi]=legRange(l1,l2,cfg);
    if(xy>hi*hi) return {1,0};
    return {std::max(cfg.minPelvis,std::sqrt(std::max(0.,lo*lo-xy))-d.z),
            std::min(cfg.maxPelvis,std::sqrt(hi*hi-xy)-d.z)};
}
inline void solveLeg(Pose& p,const Rig& r,int s,V goal,const Q& heading,const Config& cfg,Output& out) {
    int h=hip(s),k=h+1,a=k+1;
    double u=(r.rest[k].p-r.rest[h].p).size(),v=(r.rest[a].p-r.rest[k].p).size();
    V delta=goal-p[h].p;
    auto [minimum,maximum]=legRange(u,v,cfg);
    const double length=std::clamp(delta.size(),minimum,maximum);
    V dir=delta.size()<1.e-8?V{0,0,-1}:delta.unit();
    V pole=heading.apply(r.pole[s]);
    V knee=p[k].p-p[h].p;
    V axis=knee-dir*knee.dot(dir);
    if(axis.size()<1 || axis.dot(pole)<0) axis=pole-dir*pole.dot(dir);
    if(axis.size()<1.e-6) axis=dir.cross(std::abs(dir.y)<.8?V{0,1,0}:V{1,0,0});
    double along=(length*length+u*u-v*v)/(2*length);
    V joint=p[h].p+dir*along+axis.unit()*std::sqrt(std::max(0.,u*u-along*along));
    V ankle=p[h].p+dir*length;
    // Targets may already have moved independently of their bones (stairs,
    // pelvis offsets). Swing the actual bind axis in the incoming orientation
    // onto the solved segment. The shortest arc preserves the incoming twist.
    auto aim=[&](int bone,V solved) {
        const V axis=r.rest[bone].local(r.rest[bone+1].p);
        Q& rotation=p[bone].q;
        rotation=between(rotation.apply(axis),solved)*rotation;
    };
    aim(h,joint-p[h].p);
    aim(k,ankle-joint);
    p[k].p=joint;
    p[a+1].p=p[a+1].p+(ankle-p[a].p);
    p[a].p=ankle;
    out.residual=std::max(out.residual,(ankle-goal).size());
}
inline void solve(const Rig& r,const Input& f,const Plan& plan,const Ground& g,const Config& cfg,
                  const Output& prev,Output& out) {
    const auto& fit=plan.shoe->fit;
    out.pose=plan.pose; out.shoe=plan.shoe; out.id=f.id; out.style=plan.style; out.ticket=plan.ticket;
    auto& p=out.pose;
    const auto& ctx=f.scene;
    out.level=plan.level;
    if(f.flying() || plan.level==Detail::L2) {
        for(int s=0;s<2;++s)out.hidden[s]=f.clothing[s]|fit.profile.hide;
        if(p[Pelvis].p.z>ctx.maxPelvisZ){out.limited=true;out.reason="ClearanceDenied";}
        return;
    }
    if(ctx.mode==Mode::Unknown) {
        out.pose=f.pose;out.reason="UnknownContext";
        for(int s=0;s<2;++s)out.hidden[s]=f.clothing[s]|fit.profile.hide;
        return;
    }
    bool seat=ctx.seated(),action=ctx.action.active(ctx.time);
    V shift{};
    if(seat)shift=(ctx.seat.target()-p[Pelvis].point(ctx.seat.marker))*ctx.seat.weight;
    p[Pelvis].p=p[Pelvis].p+shift;
    V goals[2];
    Interval intervals[2];
    double load[2]{};
    for(int s=0;s<2;++s) {
        out.hidden[s]=f.clothing[s]|fit.profile.hide;
        const int h=hip(s),a=h+2;
        auto& c=out.foot[s];
        p[h].p=p[h].p+shift;
        if(!f.teleport && f.dt<=.1 && !plan.skipGround) c=prev.foot[s];
        const Contact old=c;
        if(!plan.skipGround) classify(c,f.legs[s],plan,g,s,f.dt,cfg);
        auto marker=[&](int j){return fit.markers[s][j].world(p);};
        goals[s]=p[a].p;
        if(c.pivot>=0) {
            int j=c.pivot;
            const auto& hit=g.hit[s][j];
            bool held=old.pivot>=0 && old.surface==hit.surface;
            c.surface=hit.surface;
            c.heading=held?old.heading:hit.transform.q.inverse()*f.heading;
            Q yaw=planeFrame(g.hit[s],j,hit.transform.q*c.heading,cfg.maxSlope);
            double roll=c.phase==Rear?-3.:c.phase==Forefoot?(j==2?16.:1.8):0;
            Q q=yaw*Q::turn({0,1,0},roll);
            p[a].q=q*fit.calibrated[a].q;
            p[a+1].q=q*fit.calibrated[a+1].q;
            p[a+1].p=p[a].p+q.apply(fit.calibrated[a+1].p-fit.calibrated[a].p);
            if(fit.profile.flexible && c.phase==Forefoot)
                rotateChain(p,a+1,a+1,Q::turn(yaw.apply({0,1,0}),j==2?-2.:-1.6));
            // Solve the old pivot at the new orientation first, then acquire the new contact.
            V projected=marker(j);
            if(held) projected=projected+(hit.transform.point(old.local)-marker(old.pivot));
            V target=projected-hit.normal*(projected-hit.point).dot(hit.normal);
            c.local=hit.transform.local(target);
            out.target[s]=target;
            goals[s]=p[a].p+(target-marker(j));
            load[s]=f.legs[s].authored?f.legs[s].curves[j]:1.;
        } else {
            c.surface=0;
            if(ctx.mode==Mode::Vehicle && s==1 && action) {
                goals[s]=goals[s]+(ctx.action.target()-marker(1)-p[a].q.apply(ctx.action.marker))*ctx.action.weight;
            } else if(!plan.skipGround) {
                // Preserve the animated orientation. Guard the entire swinging sole.
                for(int j=0;j<5;++j) if(g.hit[s][j].valid(cfg.maxSlope)) {
                    auto& hit=g.hit[s][j];
                    double push=0;
                    for(const auto& v:plan.shoe->sole[s]) {
                        V point=v.at(p)+(goals[s]-p[a].p);
                        if(hit.spans(point))push=std::max(push,(hit.point-point).dot(hit.normal));
                    }
                    goals[s]=goals[s]+hit.normal*push;
                }
            }
        }
        intervals[s]=reach(p[h].p,goals[s],(r.rest[h+1].p-r.rest[h].p).size(),
                           (r.rest[a].p-r.rest[h+1].p).size(),cfg);
    }
    double lo=std::max(intervals[0].low,intervals[1].low),hi=std::min(intervals[0].high,intervals[1].high);
    if(seat || ctx.mode==Mode::Vehicle || f.flying())lo=hi=0;
    else if(lo>hi) {
        out.limited=true;
        const auto& best=intervals[load[1]>load[0]?1:0];
        lo=best.low; hi=best.high;
    }
    const double ceiling=ctx.maxPelvisZ-p[Pelvis].p.z;
    if(ceiling<lo) {out.limited=true;out.reason="ClearanceDenied";out.residual=lo-ceiling;}
    else hi=std::min(hi,ceiling);
    out.offset=lo<=hi?std::clamp(0.,lo,hi):0;
    p[Pelvis].p.z+=out.offset;
    for(int s=0;s<2;++s) {
        p[hip(s)].p.z+=out.offset;
        bool hang=seat && (intervals[s].high<0 || intervals[s].low>0) && ctx.mode==Mode::Seat;
        if(hang)out.foot[s]={};
        auto residual=out.residual;
        solveLeg(p,r,s,goals[s],f.heading,cfg,out);
        if(hang || ctx.mode==Mode::Vehicle)out.residual=residual;
        if(!plan.skipGround && !out.limited) {
            for(const auto& hit:g.hit[s])if(hit.valid(cfg.maxSlope)) {
                for(auto& sample:plan.shoe->sole[s]) {
                    V point=sample.at(p);
                    double depth=(hit.point-point).dot(hit.normal);
                    if(depth>5. && hit.spans(point)) {
                        out.limited=true;out.reason="PlacementBlocked";
                        out.residual=std::max(out.residual,depth);
                    }
                }
            }
        }
    }
    if(out.reason.empty() && (out.limited || out.residual>.001)) {out.limited=true;out.reason="ReachLimited";}
    auto& interaction=out.interaction;
    if(seat)interaction.measure(ctx.seat,p[Pelvis].point(ctx.seat.marker));
    if(action && ctx.mode==Mode::Vehicle)
        interaction.measure(ctx.action,fit.markers[1][1].world(p)+p[AnkleR].q.apply(ctx.action.marker));
    else if(action)reachHand(ctx,p[Pelvis].p,f.heading,interaction);
    if(!interaction.failed.empty()) {
        out.reason="InteractionUnreachable";out.residual=std::max(out.residual,interaction.error);
        interaction.success=false;
    }
    if(out.limited)interaction.success=false;
}
} // namespace hh::motion

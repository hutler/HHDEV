#include "HHFit.h"
#include "HHPlayer.h"
#include "../Source/HeelLab/HeelMetrics.h"
#include "../Source/HeelLab/Q65.h"
#include <cassert>
#include <cstdio>

static void checkLegBindings(hh::Rig rig) {
    using namespace hh;
    using namespace hh::motion;
    // Non-identity bind axes, independent leg twist, translated hip, and
    // ankle-only offsets like the steps in the HeelLab course.
    for(int s=0;s<2;++s) {
        int h=hip(s);
        rig.rest[h].q=Q::turn({1,3,2},s?42:-59);
        rig.rest[h+1].q=Q::turn({2,1,-1},s?-95:76);
    }
    assert(validate(rig,rig.id).empty());
    for(double rise:{0.,180.,250.}) {
        Pose p=rig.rest;
        Output out{};
        for(int s=0;s<2;++s) {
            int h=hip(s),k=h+1,a=k+1;
            p[h].p.z-=37;
            p[a].p=p[a].p+V{s?145.:-105.,20.,rise};
            const V axis=(rig.rest[a].p-rig.rest[k].p).unit();
            p[k].q=Q::turn(axis,s?28.:-35.)*p[k].q;
            Q incoming=p[k].q;
            V goal=p[a].p;
            solveLeg(p,rig,s,goal,{},Config{},out);
            assert((p[a].p-goal).size()<1.e-6);
            Q twistPreserved=between(axis,p[a].p-p[k].p)*incoming;
            assert(std::abs((p[k].q*twistPreserved.inverse()).w)>1.-1.e-9);
        }
        assert(heeltest::bindingError(rig,p)<1.e-6);
        Pose corrupt=p;
        corrupt[KneeR].q=Q::turn({1,0,0},30)*corrupt[KneeR].q;
        assert(heeltest::bindingError(rig,corrupt)>100);
    }
}

int main() {
    using namespace hh;
    assert(estimate(20,20,160)==0 && std::abs(estimate(100,0,160)-32)<.01);
    assert(estimate(150,50,160)==estimate(100,0,160));
    assert(lift(145,65)==80 && lift(195,65)-lift(145,65)==50);
    for(double y:{-42.,42.}) {
        V v{120,y,-11};
        Q q=Q::turn({1,3,2},31);
        assert((fromUE(toUE(v))-v).size()<1e-10);
        assert((fromUE(reflect(q).apply(toUE(v)))-q.apply(v)).size()<1e-10);
    }
    Rig r;
    r.id="test.human@1";
    for (int j=0;j<Count;++j) { r.index[j]=j; r.parent[j]=Parents[j]; }
    r.rest[Pelvis].p.z=975;
    for (int s=0;s<2;++s) {
        double y=s?-100:100;
        int h=hip(s);
        r.rest[h].p={0,y,930};
        r.rest[h+1].p={25,y,480};
        r.rest[h+2]={{0,y,65},Q::turn({0,0,1},s?90:-90)};
        r.rest[h+3].p={140,y,22};
    }
    checkLegBindings(r);
    Character a,b;
    assert(a.BindRig(r,r.id).empty() && b.BindRig(r,r.id).empty());
    assert(!a.BindRig(r,"other").empty());
    Rig bad=r; bad.index[KneeL]=-1; assert(!a.BindRig(bad,r.id).empty());
    bad=r; bad.scale.y=2; assert(!a.BindRig(bad,r.id).empty());
    auto f=a.PrepareFrame(1,r.rest,{CalfLow,0});
    Result x,y;
    assert(!a.SolveFrame(f,{2},nullptr,x));
    assert(a.SolveFrame(f,{1},nullptr,x) && a.SolveFrame(f,{1},nullptr,y));
    for (int i=0;i<Count;++i) {
        assert((x.pose[i].p-r.rest[i].p).size()==0 && (x.pose[i].p-y.pose[i].p).size()==0);
        assert((x.pose[i].q.apply({1,2,3})-r.rest[i].q.apply({1,2,3})).size()==0);
    }
    assert(!a.CommitFrame(a.PrepareFrame(2,r.rest),x));
    assert(!b.CommitFrame(b.PrepareFrame(1,r.rest),x) && !b.SolveFrame(f,{1},nullptr,x));
    assert(a.CommitFrame(f,x) && !a.CommitFrame(f,y) && !b.current().id);
    Profile shoe; shoe.rig=r.id; shoe.hide=Heel; shoe.flexible=true;
    for(auto& d:shoe.leg) d={145,31,-27,{{{-25,0,0},{130,0,0},{195,0,7}}}};
    Fit fit;
    assert(calibrate(a.skeleton(),shoe,fit).empty());
    auto frame=a.PrepareFrame(2,r.rest,{CalfLow,0});
    assert(a.SolveFrame(frame,{2},&fit,x));
    assert(x.hidden[0]==(CalfLow|Heel) && x.hidden[1]==Heel && x.pose[Root].p.z==0);
    for(int s=0;s<2;++s) {
        assert(fit.markers[s][2].bone==hip(s)+3);
        assert(std::abs(fit.markers[s][2].world(x.pose).z-7)<1e-7);
        V forward=x.pose[hip(s)+2].q.apply(r.rest[hip(s)+2].q.inverse().apply({1,0,0}));
        assert(std::abs(forward.z+std::sin(31*Rad))<1e-7);
    }
    assert(a.BindRig(r,r.id).empty() && !a.CommitFrame(frame,x) && !a.current().id);
    bad=r; bad.rest[KneeR].p.x+=.5;
    assert(a.BindRig(bad,bad.id).empty());
    assert(!a.SolveFrame(a.PrepareFrame(3,bad.rest),{3},&fit,x) && !a.current().id);
    heeltest::Track track;
    heeltest::Observation o;
    track.sample(o,true,true,{100,0,4},{},{},{0,0,1},1);
    assert(o.m1==4 && o.m2==0 && !o.pass());
    track.sample(o,false,false,{},{},{},{0,0,1},1);
    o={}; track.sample(o,true,true,{0,0,0},{},{},{0,0,1},1);
    track.sample(o,true,true,{100,5,3},{{100,0,0},{}},{},{0,0,1},1);
    assert(o.m1==3 && o.m2==5 && o.pass());
    track.sample(o,true,true,{100,11,0},{{100,0,0},{}},{},{0,0,1},2);
    assert(o.m2==6 && !o.pass());
    o={}; track.sample(o,true,false,{},{},{},{0,0,1},2); assert(o.missed && !o.pass());
    o={}; o.depth({0,0,-4},{},{0,0,1}); assert(o.m6==4 && !o.pass() && o.pass(true));
    o={}; o.segment({},{101,0,0},100); assert(!o.pass());
    o={}; o.rigid({},{102,0,0},100); assert(!o.pass());
    o={}; o.target({},{6,0,0}); assert(!o.pass() && o.pass(false,10));
    o={}; o.revisions(2,1,2); assert(o.m7==1 && !o.pass());
    assert(validate(r,r.id).empty());
    for(int model=0;model<4;++model) {
        Profile test=q65::bare();
        test.flexible=model<2;
        for(auto& d:test.leg) d.ankleZ=q65::Heights[model];
        assert(calibrate(r,test,fit).empty());
        for(int s=0;s<2;++s) {
            q65::Mesh mesh(fit,s,model);
            for(int j=0;j<3;++j) assert((mesh.marker(j,fit.calibrated)-fit.markers[s][j].world(fit.calibrated)).size()<1e-6);
        }
    }
    using namespace hh::motion;
    auto resource=[&](Profile profile) {
        auto item=std::make_shared<Shoe>();
        assert(calibrate(r,profile,item->fit).empty());
        return item;
    };
    auto bare=resource(q65::bare());
    shoe.id="heel"; shoe.model="model";shoe.revision=1;shoe.style=.25;
    auto pump=resource(shoe);
    Player user;
    assert(user.BindRig(r,bare));
    Input in;in.id=1;in.dt=1./60;in.pose=r.rest;
    Ground ground;
    for(auto& side:ground.hit) for(auto& hit:side) {hit.surface=1;hit.normal={0,0,1};}
    Plan plan;
    auto tick=[&]() {
        assert(user.PrepareFrame(in,plan));
        ground.id=in.id;
        assert(user.CommitFrame(in,plan,ground));
        assert(!user.CommitFrame(in,plan,ground));
        ++in.id;
    };
    assert(user.PrepareFrame(in,plan) && !user.CommitFrame(in,plan,ground));
    Player other;assert(other.BindRig(r,bare));
    ground.id=in.id;
    assert(!other.CommitFrame(in,plan,ground));
    user.Reset();assert(!user.CommitFrame(in,plan,ground));
    auto late=user.RequestEquip("old",1);
    tick();assert(user.visible().shoe==bare && user.visible().foot[0].phase==Swing);
    auto fresh=user.RequestEquip("heel",1);
    assert(user.Complete(fresh.id,pump) && !user.Complete(late.id,bare));
    in.deferred=true;tick();assert(user.visible().shoe==bare);
    in.deferred=false;tick();assert(user.visible().shoe==pump && user.visible().event==Event::EquipApplied);
    assert(user.RequestEquip("heel",1).state==State::AlreadyActive);
    in.style=1;
    for(int i=1;i<=9;++i) {
        tick();assert(std::abs(user.visible().style-i*.25/9)<1.e-6);
    }
    in.style=0;
    tick();assert(user.visible().event==Event::None);
    auto failed=user.RequestEquip("heel",2);
    assert(user.Complete(failed.id,pump));tick();
    assert(user.visible().shoe==pump && user.visible().event==Event::EquipFailed);
    tick();assert(user.visible().event==Event::None);
    in.source={pump,true,true,true,false};in.pose=pump->fit.calibrated;
    assert(user.PrepareFrame(in,plan));
    for(int j=0;j<Count;++j) assert((plan.pose[j].p-in.pose[j].p).size()<1.e-7);
    in.source.shoe.reset();assert(!user.PrepareFrame(in,plan));
    in.source={};in.pose=r.rest;
    user.Unequip();tick();
    for(int hz:{30,60,120}) {
        user.Reset();in.dt=1./hz;
        auto& sig=in.legs[0];sig={};sig.authored=false;
        tick();assert(user.visible().foot[0].phase==Swing);
        for(int j=0;j<int(std::ceil(.030*hz));++j) tick();
        assert(user.visible().foot[0].phase==Full);
        sig.events=true;sig.controller={0,.8,0};tick();assert(user.visible().foot[0].pivot==1);
        sig.controller={0,.2,0};tick();assert(user.visible().foot[0].pivot==1);
        sig.controller={0,.19,0};tick();assert(user.visible().foot[0].phase==Swing);
        sig.authored=true;sig.curves={0,.8,0};tick();assert(user.visible().foot[0].pivot==1);
        ground.hit[0][1].surface=0;tick();assert(user.visible().foot[0].phase==Swing);
        ground.hit[0][1].surface=1;
        for(auto& leg:in.legs) leg.curves={1,1,0};
        tick();
        for(auto& t:in.pose)t.p.x+=50;
        tick();assert(std::abs(user.visible().pose[AnkleL].p.x)<1.e-5);
        in.teleport=true;tick();assert(std::abs(user.visible().pose[AnkleL].p.x-50)<1.e-5);
        in.teleport=false;in.pose=r.rest;in.dt=.101;tick();
        assert(std::abs(user.visible().pose[AnkleL].p.x)<1.e-5);
        in.legs[1]={};
    }
    in.dt=.01;in.legs[0].curves={1,1,0};in.legs[1].curves={.8,.8,0};
    for(auto& hit:ground.hit[1])hit.point.z=-2000;
    tick();assert(user.visible().limited && user.visible().residual>100);
    auto blocked=user.RequestEquip("heel",1);
    assert(user.Complete(blocked.id,pump) && user.PrepareFrame(in,plan));
    ground.id=in.id;
    assert(!user.CommitFrame(in,plan,ground) && user.visible().shoe==bare);
    tick();assert(user.visible().event==Event::EquipFailed && user.visible().shoe==bare);
    assert(std::abs(user.visible().pose[AnkleL].p.z-65)<1.e-6);
    for(int s=0;s<2;++s)for(int j=hip(s);j<hip(s)+3;++j) {
        const auto& p=user.visible().pose;
        assert(std::abs((p[j+1].p-p[j].p).size()-(r.rest[j+1].p-r.rest[j].p).size())<1.e-6);
    }
    Hit floor;floor.normal={0,0,1};floor.surface=1;
    Hit step=floor;step.surface=2;
    assert(compatiblePlane(floor,step));
    step.moving=true;assert(!compatiblePlane(floor,step));step.moving=false;
    step.point.z=10;assert(compatiblePlane(floor,step));
    step.point.z=10.01;assert(!compatiblePlane(floor,step));step.point.z=0;
    step.normal=Q::turn({1,0,0},15).apply(floor.normal);
    assert(compatiblePlane(floor,step) && !step.valid(14));
    step.normal=Q::turn({1,0,0},15.01).apply(floor.normal);
    assert(!compatiblePlane(floor,step));
    step.normal={1,0,0};assert(!step.valid());
    step=floor;step.allowed=false;assert(!step.valid());
    StepGate gate;StepSource source;source.cycle=1;source.useNotify=true;
    assert(!gate.accept(source,0));
    source.notify=true;assert(gate.accept(source,0) && !gate.accept(source,1));
    gate.accept(source,-1);assert(!gate.accept(source,0));
    gate.accept(source,-1);source.cycle=2;source.split=true;source.useNotify=false;
    assert(gate.accept(source,0) && gate.accept(source,1) && !gate.accept(source,2));
    auto invalid=user.Save();invalid.revision++;
    assert(user.Restore(invalid,bare)==0 && user.visible().reason=="MissingProfile" && !user.request());
    user.Restore(user.Save(),bare);
    in.scene.mode=Mode::Unknown;tick();
    assert(user.visible().reason=="UnknownContext" && plan.skipGround);
    for(int j=0;j<Count;++j)assert((user.visible().pose[j].p-in.pose[j].p).size()==0);
    in.scene.mode=Mode::Pair;in.scene.critical=true;
    for(auto& side:ground.hit)for(auto& hit:side)hit=floor;
    auto delayed=user.RequestEquip("heel",1);
    assert(user.Complete(delayed.id,pump));tick();
    assert(user.visible().deferred && user.visible().shoe==bare);
    in.scene={};tick();assert(user.visible().shoe==pump);
    auto collision=resource(q65::bare());
    collision->sole[0].push_back({collision->fit.markers[0][2],{},0});
    assert(user.BindRig(r,collision));
    ground.hit[0][2].point.z=80;ground.hit[0][2].surface=3;
    tick();assert(user.visible().reason=="PlacementBlocked" && user.visible().residual>5);
    ground.hit[0][2]=floor;
    ground.hit[0][1].surface=3;ground.hit[0][1].moving=true;
    in.legs[0].curves={.8,1,0};tick();
    assert(user.visible().foot[0].phase==Partial && user.visible().foot[0].pivot==1);
    in.legs[0].curves={1,.8,0};tick();
    assert(user.visible().foot[0].phase==Partial && user.visible().foot[0].pivot==0);
    user.Unbind();assert(!user.ownsIK() && !user.PrepareFrame(in,plan));
    std::puts("Core OK: axes, pose, fit, M1-M7, source, tickets, contacts, fallback, reach, reset, surfaces, contexts, events, restore");
}

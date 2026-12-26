#pragma once
#include "HHPlayer.h"

namespace hh::motion {
// One driver per player. Epoch changes when the host changes the support scene.
// Only static geometry is reusable for the intervening L1 frame.
class DetailDriver {
    Ground cache;
    uint64_t generation=0,epoch=0,ticket=0;
    bool reusable=false;
    Pose from{},shown{};
    Detail last=Detail::L0;
    double elapsed=.15;
    static Q mix(Q a,Q b,double t) {
        double s=(a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w)<0?-t:t;
        Q q{a.x*(1-t)+b.x*s,a.y*(1-t)+b.y*s,a.z*(1-t)+b.z*s,a.w*(1-t)+b.w*s};
        double d=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
        return {q.x/d,q.y/d,q.z/d,q.w/d};
    }
    void blend(const Pose& dest,double t) {
        // Blend local transforms; linear interpolation of world joints shortens bones.
        shown[Root]=dest[Root];
        for(int i=Pelvis;i<Count;++i) {
            int j=Parents[i];
            V a=from[j].local(from[i].p),b=dest[j].local(dest[i].p);
            V pos=i==Pelvis?a*(1-t)+b*t:mix({},between(a,b),t).apply(a);
            Q rotation=mix(from[j].q.inverse()*from[i].q,dest[j].q.inverse()*dest[i].q,t);
            shown[i]={shown[j].point(pos),shown[j].q*rotation};
        }
    }
public:
    Player player;
    int probes=0;
    const Pose& pose()const{return shown;}
    double alpha()const{return elapsed/.15;}
    template<class Raycast>
    bool advance(Input f,uint64_t sceneRevision,Raycast&& probe) {
        probes=0;
        if(f.dt==0 || f.id==player.visible().id)return false;
        if(epoch!=sceneRevision)f.teleport=true;
        for(int pass=0;pass<2;++pass) {
            Plan plan;
            if(!player.PrepareFrame(f,plan))return false;
            bool reset=generation!=plan.generation || epoch!=sceneRevision || f.teleport || f.dt>.1 ||
                       ticket!=plan.ticket || f.flying();
            bool cheap=plan.level==Detail::L1 && !plan.skipGround;
            bool reuse=cheap && !reset && reusable && cache.id+1==f.id;
            if(!reuse) {
                cache={};cache.id=f.id;
                if(!plan.skipGround)probes+=probe(plan,player.config,cache);
            } else cache.id=f.id;
            reusable=false;
            if(!player.CommitFrame(f,plan,cache))continue;
            reusable=cheap && !reuse;
            if(reusable)for(auto& side:cache.hit)for(auto& hit:side)if(hit.moving)reusable=false;
            if(reset || f.scene.action.active(f.scene.time) || f.scene.seated())elapsed=.15;
            else if(last!=plan.level){from=shown;elapsed=0;}
            elapsed=std::min(.15,elapsed+f.dt);
            if(elapsed<.15)blend(player.visible().pose,alpha());
            else shown=player.visible().pose;
            generation=plan.generation;epoch=sceneRevision;ticket=plan.ticket;last=plan.level;
            return true;
        }
        return false;
    }
};
}

#pragma once
#include "HHMotion.h"

namespace hh::motion {
struct Ticket {uint64_t id;State state;};
class Player {
    Rig rig;
    Asset bare,pending;
    std::string requested,error;
    int revision=0;
    uint64_t serial=0,waiting=0,generation=0;
    bool enabled=false;
    double styleTarget=0,styleTime=0;
    Output current;
    StepGate gates[2];
    double savedStyle=0;
    bool restoring=false;
    bool compatible(const Asset& asset)const {
        if(!asset || asset->fit.profile.rig!=rig.id) return false;
        for(int i=0;i<Count;++i) {
            const auto& a=asset->fit.reference[i];const auto& b=rig.rest[i];
            if((a.p-b.p).size()>.00001 || std::abs((a.q*b.q.inverse()).w)<.999999) return false;
        }
        return true;
    }
    void cancel() {waiting=0;pending.reset();error.clear();requested.clear();}
public:
    Config config;
    const Output& visible() const {return current;}
    bool ownsIK()const {return enabled;}
    uint64_t request()const {return waiting;}
    SaveData Save()const {
        if(!enabled)return {};
        auto& p=current.shoe->fit.profile;
        return {p.id,rig.id,p.revision,savedStyle};
    }
    // The host resolves the key against the destination scene's catalog.
    // Use the returned style for subsequent Input frames.
    double Restore(const SaveData& data,Asset resolved) {
        if(!enabled)return 0;
        ++generation;cancel();current={};current.pose=rig.rest;current.shoe=bare;
        gates[0]={};gates[1]={};styleTime=styleTarget=savedStyle=0;restoring=true;
        if(data.rig!=rig.id || !compatible(resolved) || resolved->fit.profile.id!=data.profile ||
           resolved->fit.profile.revision!=data.revision || !(data.style>=0 && data.style<=1))
            error="MissingProfile";
        else {current.shoe=resolved;savedStyle=data.style;}
        current.hidden.fill(current.shoe->fit.profile.hide);
        current.reason=error;
        return savedStyle;
    }
    void Reset() {
        ++generation;
        cancel();styleTarget=current.style;styleTime=0;
        current.foot[0]={};current.foot[1]={};
        current.event=Event::None;current.reason.clear();current.events.clear();
    }
    void Unbind() {++generation;enabled=false;cancel();current={};styleTarget=styleTime=0;bare.reset();rig={};}
    bool BindRig(Rig r,Asset base) {
        Unbind();
        gates[0]={};gates[1]={};savedStyle=0;restoring=false;
        if(!base || !validate(r,base->fit.profile.rig).empty()) return false;
        rig=std::move(r);
        if(!compatible(base)) return false;
        bare=base; current.shoe=base;current.pose=rig.rest; enabled=true;return true;
    }
    void Disable(const Pose& clean,Mask clothing) {
        Reset();enabled=false;
        current={};current.pose=clean;current.hidden=clothing;styleTarget=styleTime=0;
    }
    bool Enable() {
        if(enabled || !bare) return false;
        current.shoe=bare;enabled=true;return true;
    }
    Ticket RequestEquip(const std::string& id,int rev) {
        if(!enabled) return {0,State::Disabled};
        const auto& p=current.shoe->fit.profile;
        bool same=id==p.id && rev==p.revision;
        cancel();
        if(same) return {current.ticket,State::AlreadyActive};
        waiting=++serial;requested=id;revision=rev;
        return {waiting,State::Loading};
    }
    bool Complete(uint64_t id,Asset loaded) {
        if(!enabled || !id || waiting!=id || pending || !error.empty()) return false;
        if(!compatible(loaded) || requested!=loaded->fit.profile.id || revision!=loaded->fit.profile.revision)
            error="InvalidResource";
        else pending=std::move(loaded);
        return true;
    }
    Ticket Unequip() {
        if(!bare) return {0,State::Disabled};
        auto t=RequestEquip(bare->fit.profile.id,bare->fit.profile.revision);
        if(t.state==State::Loading) Complete(t.id,bare);
        return t;
    }
    bool PrepareFrame(const Input& f,Plan& plan)const {
        if(!enabled || f.id<=current.id || !std::isfinite(f.dt) || f.dt<=0 || !f.heading.valid() ||
            !(f.style>=0 && f.style<=1) || !f.scene.valid() || !(config.maxSlope>=0 && config.maxSlope<90)) return false;
        const auto& src=f.source;
        if((src.pitch || src.toe || src.height || src.style || src.shoe) && !compatible(src.shoe)) return false;
        for(auto& t:f.pose) if(!t.p.finite() || !t.q.valid()) return false;
        if(config.minKneeDeg<0 || config.minKneeDeg>=config.maxKneeDeg || config.maxKneeDeg>180 ||
           !(config.reserve>0) || config.minPelvis>config.maxPelvis)return false;
        for(int s=0;s<2;++s) {
            int h=hip(s);
            auto range=legRange((rig.rest[h+1].p-rig.rest[h].p).size(),(rig.rest[h+2].p-rig.rest[h+1].p).size(),config);
            if(!(range.low<=range.high))return false;
            const auto& sig=f.legs[s];
            if(!std::isfinite(f.steps[s].intensity))return false;
            if(sig.authored || sig.events)for(double w:(sig.authored?sig.curves:sig.controller))
                if(!(w>=0 && w<=1))return false;
        }
        plan.owner=this;plan.generation=generation;
        const bool switching=pending && !f.defer();
        plan.level=f.level();
        plan.skipGround=f.flying() || f.scene.mode==Mode::Vehicle || f.scene.mode==Mode::Unknown || plan.level==Detail::L2;
        plan.shoe=switching?pending:current.shoe;
        plan.ticket=switching?waiting:current.ticket;
        plan.id=f.id;
        const double desired=f.style*plan.shoe->fit.profile.style;
        const double time=desired==styleTarget?styleTime:config.styleSeconds;
        plan.style=f.style==0?0:time<=f.dt?desired:current.style+(desired-current.style)*f.dt/time;
        plan.pose=adjust(rig,f,plan.shoe->fit,plan.style);
        return true;
    }
    bool CommitFrame(const Input& f,const Plan& plan,const Ground& g) {
        if(!enabled || plan.owner!=this || plan.generation!=generation || !plan.shoe ||
           g.id!=f.id || plan.id!=f.id || current.id>=f.id) return false;
        const bool apply=pending && !f.defer();
        if(plan.shoe!=(apply?pending:current.shoe) || plan.ticket!=(apply?waiting:current.ticket)) return false;
        Output next;
        if(plan.level!=current.level)solve(rig,f,plan,g,config,Output{},next);
        else solve(rig,f,plan,g,config,current,next);
        next.deferred=waiting && f.defer();
        if(apply && (next.limited || !next.interaction.failed.empty())) {
            // Keep the entire old publication. Re-evaluate the active pair with fresh probes.
            pending.reset();error=next.reason;return false;
        }
        if(apply) {next.event=Event::EquipApplied;cancel();}
        else if(!error.empty()) {next.event=Event::EquipFailed;next.reason=error;cancel();}
        double goal=f.style*plan.shoe->fit.profile.style;
        styleTime=std::max(0.,(goal==styleTarget?styleTime:config.styleSeconds)-f.dt);
        styleTarget=goal;
        savedStyle=f.style;
        for(int s=0;s<2;++s) {
            int j=next.foot[s].pivot;
            if(next.limited)continue;
            StepSource source=f.steps[s];
            bool far=plan.level==Detail::L2;
            if(far && !f.flying()) {
                auto w=f.legs[s].authored?f.legs[s].curves:f.legs[s].controller;
                j=w[0]>=config.engage?0:w[1]>=config.engage?1:w[2]>=config.engage?2:-1;
                source.useNotify=true;
            }
            bool emit=gates[s].accept(source,j);
            if(restoring){gates[s].emitted=3;continue;}
            if(!emit || (far && !source.notify))continue;
            const auto& profile=next.shoe->fit.profile;
            auto& mat=far?f.clipMaterial:g.hit[s][j].material;
            next.events.push_back({f.character,f.id,gates[s].cycle,s,j,profile.id,mat,
                plan.shoe->fit.markers[s][j].world(next.pose),std::clamp(f.steps[s].intensity,0.,1.),
                f.soundAvailable && !profile.sound.empty()?profile.sound:mat});
        }
        restoring=false;
        current=std::move(next);
        return true;
    }
};
} // namespace hh::motion

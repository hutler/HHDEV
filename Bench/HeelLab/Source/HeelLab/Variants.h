#pragma once
#include "Q65.h"
#include "HHLabB.h"
#include "HHAdapter.h"

namespace variants {
inline constexpr const char* Ids[]={"test.human@1","Q65.short@1","Q65.long@1",
    "LabB.base@1","LabB.short@1","LabB.long@1","LabB.Fixed.base@1","LabB.Fixed.short@1","LabB.Fixed.long@1"};
inline constexpr const TCHAR* Styles[]={TEXT("bare"),TEXT("flat"),TEXT("pump"),TEXT("platform"),
    TEXT("ankleboot"),TEXT("boot"),TEXT("wedge"),TEXT("open"),TEXT("extreme")};
inline constexpr const char* Models[]={"bare@1","shoe.flat@1","shoe.pump@2","shoe.platform@1",
    "shoe.ankleboot@1","shoe.boot@1","shoe.wedge@1","shoe.open@1","shoe.extreme@1"};
struct Reference {
    hh::Rig rig;
    hh::labb::Binding binding;
    hh::labb::Skeleton source;
    int variant=0;
    bool build(const hh::Rig& base,int v) {
        using namespace hh;
        if(v<0 || v>=9)return false;
        variant=v;rig=base;rig.id=Ids[v];source.clear();
        // Scale anatomical segments once at import. Keep the two ankle origins
        // fixed, carry the pelvis by the mean change in leg height.
        double scale=v%3==0?0:v%3==1?-.05:.05;
        for(int s=0;s<2;++s) {
            int h=hip(s);
            auto& p=rig.rest;
            V thigh=p[h].p-p[h+1].p,shin=p[h+1].p-p[h+2].p;
            V delta=(thigh-shin)*scale;
            p[h+1].p=p[h+1].p-shin*scale;
            p[h].p=p[h].p+delta;p[Pelvis].p=p[Pelvis].p+delta*.5;
        }
        if(v<3)return validate(rig,rig.id).empty();
        Transform component[Count];
        for(int j=0;j<Count;++j) {
            auto t=rig.rest[j];
            if(j>Root)t.p.z+=5;
            t.q=j==Root?Q{}:Q::turn({0,0,1},90)*Q::turn({1,0,0},j>=HipL?90:0);
            component[j]=t;
        }
        auto add=[&](const char* name,int parent,Transform t,Transform baseT) {
            source.push_back({name,parent,{baseT.local(t.p),baseT.q.inverse()*t.q}});
        };
        add("origin",-1,component[Root],{});
        Transform helper{{10,0,50},Q::turn({0,0,1},-32)};
        add("motion",0,helper,component[Root]);
        add("seat",1,component[Pelvis],helper);
        for(int s:{1,0}) {
            int parent=2;
            for(int j=hip(s);j<hip(s)+(v>=6?3:4);++j) {
                add(labb::Binding::names[j],parent,component[j],component[Parents[j]]);
                parent=int(source.size())-1;
            }
        }
        auto tip=component[AnkleL].local(component[ToeL].p);
        if(!binding.read(source,Ids[v],tip,v<6).empty())return false;
        rig=binding.rig;rig.maxPitch=50;
        return true;
    }
    hh::Profile bare()const {
        auto profile=q65::bare();profile.rig=rig.id;
        profile.flexible=variant<6;
        for(auto& d:profile.leg)d.ankleZ=rig.ankleZ;
        return profile;
    }
};
inline TSet<FString> registered() {
    TSet<FString> models;
    for(int i=1;i<9;++i)models.Add(UTF8_TO_TCHAR(Models[i]));
    return models;
}
bool load(const Reference& ref,int style,hh::Fit& fit,FString& why);
}

#include "HeelLabMode.h"
#include "WalkLab.h"
#include "Course.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

void AHeelHud::DrawHUD() {
    Super::DrawHUD();
    auto* mode=GetWorld()->GetAuthGameMode<AHeelLabMode>();
    if(mode && mode->Stand && mode->Stand->Motion && !mode->Stand->bDone)
        mode->Stand->Motion->Render(*this);
}

FVector FWalkLab::Project(hh::V v)const {
    v=v-Visible().pose[hh::Root].p;
    if(Lab.View==1)return FVector(v.y,v.x,v.z-330)*.1;
    if(Lab.View==2)return FVector(v.x,-v.z,-v.y)*.1;
    return FVector(v.x,-v.y,v.z-330)*.1;
}

void FWalkLab::Render(AHUD& hud) {
    if(!Debug || Testing || !Preview.id)return;
    const auto& o=Visible();
    if(Course)Course->Draw(hud);
    const auto& profile=o.shoe->fit.profile;
    FLinearColor ink(.012f,.029f,.054f),paper(.96f,.98f,1),accent(.02f,.84f,.72f);
    auto label=[&](const FString& text,float x,float y,float size=1.f) {
        hud.DrawText(text,paper,x,y,GEngine->GetMediumFont(),size);
    };
    hud.DrawRect(ink,22,22,405,152);
    hud.DrawRect(accent,22,22,5,152);
    label(FString::Printf(TEXT("HHDEV   /   %s   r%d"),UTF8_TO_TCHAR(profile.id.c_str()),profile.revision),39,30,1.35f);
    label(FString::Printf(TEXT("Frame %llu   Request %llu %s   Pelvis %+.1f mm"),o.id,
        Hero->request()?Hero->request():o.ticket,Hero->request()?TEXT("loading"):o.event==hh::motion::Event::EquipFailed?TEXT("failed"):TEXT("active"),o.offset),39,58);
    label(FString::Printf(TEXT("Pitch %.1f deg   IK %.3f mm   %s"),profile.leg[0].pitch,o.residual,
        o.limited?TEXT("ReachLimited"):TEXT("OK")),39,78);
    const TCHAR* states[]={TEXT("Swing"),TEXT("Heel"),TEXT("Full"),TEXT("Forefoot"),TEXT("Partial")};
    const TCHAR* dots[]={TEXT("H"),TEXT("B"),TEXT("T")};
    label(FString::Printf(TEXT("Foot %.0f..%.0f deg    Knee %.0f..%.0f deg"),Lab.Rig.minPitch,Lab.Rig.maxPitch,
        Hero->config.minKneeDeg,Hero->config.maxKneeDeg),39,145);
    for(int s=0;s<2;++s) {
        const auto& c=o.foot[s];
        int a=hh::hip(s)+2;
        auto screen=[&](hh::V x){return hud.Project(Project(x));};
        auto start=screen(o.pose[a].p);
        auto knee=screen(o.pose[a-1].p);
        hud.DrawLine(start.X,start.Y,knee.X,knee.Y,ink,1.5);
        hud.DrawRect(ink,start.X-4,start.Y-4,8,8);
        double err=0;
        for(int j=0;j<3;++j) {
            auto pos=o.shoe->fit.markers[s][j].world(o.pose);
            auto P=screen(pos);
            auto ray=Preview.marker(s,j);
            auto top=screen(ray+hh::V{0,0,Hero->config.up});
            auto end=screen(ray-hh::V{0,0,Hero->config.down});
            auto& hit=Hits.hit[s][j];
            for(int k=0;k<32;k+=2) {
                auto p=top+(end-top)*(k/32.);
                auto q=top+(end-top)*((k+1)/32.);
                hud.DrawLine(p.X,p.Y,q.X,q.Y,ink,1);
            }
            if(hit.valid()) {
                auto at=screen(hit.point),n=screen(hit.point+hit.normal*40);
                hud.DrawLine(at.X,at.Y,n.X,n.Y,ink,2);
                hud.DrawLine(at.X-4,at.Y,at.X+4,at.Y,ink,2);
            }
            if(j==c.pivot) {
                auto T=screen(o.target[s]);
                err=(pos-o.target[s]).size();
                hud.DrawLine(T.X-10,T.Y,T.X+10,T.Y,accent,3);
                hud.DrawLine(T.X,T.Y-10,T.X,T.Y+10,accent,3);
            }
            hud.DrawRect(ink,P.X-5,P.Y-5,10,10);
            if(!c.down[j])hud.DrawRect(paper,P.X-3,P.Y-3,6,6);
            if(Course && Lab.View==1 && j!=c.pivot)continue;
            if(Course && Lab.View==0 && !s)continue;
            const float y=Course?P.Y+(Lab.View==2?(s?50:-70):22):P.Y+(s?14:-36);
            hud.DrawRect(ink,P.X-21,y,42,19);
            label(FString::Printf(TEXT("%s%s"),s?TEXT("R"):TEXT("L"),dots[j]),P.X-9,y+1);
        }
        label(FString::Printf(TEXT("%s   %-10s   Lock %s     Error %.3f mm"),s?TEXT("R"):TEXT("L"),
            states[c.phase],c.pivot<0?TEXT("-"):dots[c.pivot],err),39,100+s*21);
    }
}

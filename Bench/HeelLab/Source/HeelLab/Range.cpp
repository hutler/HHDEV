#include "HeelStand.h"
#include "Variants.h"
#include "HHDetail.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

bool FHeelStand::SetGallery() {
    // All four panels share a reference and have their own calibrated geometry.
    int group=View/3;
    constexpr int variantsByView[]={0,5,8,5};
    constexpr int panels[][4]={{4,5,6,8},{1,2,3,7},{4,6,7,8},{4,5,7,8}};
    variants::Reference ref;
    if(!ref.build(Original,variantsByView[group]))return false;
    Rig=ref.rig;Shapes.Reset();
    if(!Subject.BindRig(Rig,Rig.id).empty())return false;
    Flex=group==3?.6:0;
    for(int i=0;i<4;++i) {
        int n=panels[group][i];
        if(!variants::load(ref,n,Fits[i],Errors))return false;
        for(int s=0;s<2;++s)Shapes.Emplace(Fits[i],s,n);
    }
    return true;
}

bool FHeelStand::RangeCheck(FString& why) {
    using namespace hh;
    using namespace hh::motion;
    auto save=[&](const TCHAR* file,const FString& text) {
        return FFileHelper::SaveStringToFile(text,*(Output/file),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    };
    FString measure=TEXT("variant,rig,joint,index,parent,x_mm,y_mm,z_mm,qx,qy,qz,qw,length_mm,ankle_mm,maxPitch_deg\n");
    FString data=TEXT("variant,style,hz,phase,frames,M1_mm,M2_mm,M3_pct,M5_mm,M6_mm,M7_frames,ankleError_mm,pitch_deg,model,revision\n");
    FString limits=TEXT("variant,rig,ankle_mm,stack_mm,pass_deg,reject_deg,reason,toeTest\n");
    FString geometry=TEXT("{");
    FString straps=TEXT("variant,level,side,bands,minGap_mm,maxRigidError_mm,mask,probes\n");
    variants::Reference refs[9];
    for(int v=0;v<9;++v) {
        auto& ref=refs[v];
        why=FString::Printf(TEXT("bind %d"),v);
        if(!ref.build(Original,v))return false;
        auto& r=ref.rig;
        for(int j=0;j<Count;++j) {
            auto t=r.rest[j];
            double length=j?(t.p-r.rest[Parents[j]].p).size():0;
            measure+=FString::Printf(TEXT("%d,%s,%d,%d,%d,%.8f,%.8f,%.8f,%.10f,%.10f,%.10f,%.10f,%.9f,%.5f,%.1f\n"),
                v,UTF8_TO_TCHAR(r.id.c_str()),j,r.index[j],r.parent[j],t.p.x,t.p.y,t.p.z,t.q.x,t.q.y,t.q.z,t.q.w,
                length,r.ankleZ,r.maxPitch);
        }
    }
    if(!save(TEXT("references.csv"),measure))return false;
    Player player;
    Asset previous;
    for(int v=0;v<9;++v) {
        auto& ref=refs[v];const auto& r=ref.rig;
        std::vector<Transform> published(ref.source.size());
        if(v>=3) {
            auto bad=ref.source;bad[3].name="missing";
            labb::Binding reject;
            if(reject.read(bad,r.id,{1,0,0},false)!="INCOMPATIBLE_RIG")return false;
            if(v>=6 && reject.read(ref.source,r.id,{1,0,0},true)!="INCOMPATIBLE_RIG")return false;
        }
        Asset items[9];
        TArray<q65::Mesh> meshes;
        for(int n=0;n<9;++n) {
            auto item=std::make_shared<Shoe>();
            if(!variants::load(ref,n,item->fit,why))return false;
            for(int s=0;s<2;++s) {
                auto& mesh=meshes.Emplace_GetRef(item->fit,s,n);
                for(const auto& part:mesh.parts)if(part.sole)
                    for(const auto& x:part.vertices)item->sole[s].push_back({x.m0,x.m1,x.blend});
                for(int j=0;j<item->fit.profile.leg[s].count;++j) {
                    const auto& fit=item->fit;
                    if(mesh.pins[j].part<0 || (mesh.marker(j,fit.calibrated)-fit.markers[s][j].world(fit.calibrated)).size()>.001) {
                        why=FString::Printf(TEXT("geometry %d %d %d"),v,n,j);return false;
                    }
                }
            }
            items[n]=item;
            if(n) {
                if(geometry.Len()>1)geometry+=TEXT(",");
                geometry+=FString::Printf(TEXT("\"%d-%s\":["),v,variants::Styles[n]);
                int count=0;
                for(auto& part:meshes[2*n].parts) {
                    if(count++)geometry+=TEXT(",");
                    geometry+=FString::Printf(TEXT("[%u,%u,["),part.color,part.region);
                    for(size_t j=0;j+q65::Mesh::N<=part.vertices.size();j+=q65::Mesh::N) {
                        if(j)geometry+=TEXT(",");
                        V lo{1.e6,1.e6,1.e6},hi{-1.e6,-1.e6,-1.e6};
                        for(int k=0;k<q65::Mesh::N;++k) {
                            V x=part.vertices[j+k].pos(item->fit.calibrated)-V{r.rest[AnkleL].p.x,r.rest[AnkleL].p.y,0};
                            lo={std::min(lo.x,x.x),std::min(lo.y,x.y),std::min(lo.z,x.z)};
                            hi={std::max(hi.x,x.x),std::max(hi.y,x.y),std::max(hi.z,x.z)};
                        }
                        geometry+=FString::Printf(TEXT("[%.2f,%.2f,%.2f,%.2f,%.2f,%.2f]"),lo.x,lo.y,lo.z,hi.x,hi.y,hi.z);
                    }
                    geometry+=TEXT("]]");
                }
                geometry+=TEXT("]");
            }
        }
        for(auto level:{Detail::L0,Detail::L1,Detail::L2}) {
            DetailDriver d;
            if(!d.player.BindRig(r,items[0]))return false;
            const auto& profile=items[7]->fit.profile;
            if(!d.player.Complete(d.player.RequestEquip(profile.id,profile.revision).id,items[7]))return false;
            Input f;f.pose=r.rest;f.dt=1./60;f.id=1;f.detail=level;
            for(auto& leg:f.legs)leg.curves={1,1,0};
            if(!d.advance(f,1,[](const Plan& plan,const Config&,Ground& ground) {
                for(int s=0;s<2;++s)for(int j=0;j<plan.probes(s);++j) {
                    auto& hit=ground.hit[s][j];hit.surface=1;hit.normal={0,0,1};
                }
                return plan.probes(0)*2;
            }))return false;
            for(int s=0;s<2;++s) {
                auto& parts=meshes[14+s].parts;
                auto& pose=d.pose();auto& base=items[7]->fit.calibrated;
                V x=pose[hip(s)+2].q.apply(base[hip(s)+2].q.inverse().apply({1,0,0}));
                double gap=1000,last=-1000;int bands=0;
                heeltest::Observation m;
                for(auto& part:parts)if(part.color==0x176585 && part.rigid) {
                    double lo=1000,hi=-1000;auto& pivot=part.vertices.front();
                    for(auto& vert:part.vertices) {
                        double at=(vert.pos(pose)-pose[hip(s)+2].p).dot(x);
                        lo=std::min(lo,at);hi=std::max(hi,at);
                        m.rigid(pivot.pos(pose),vert.pos(pose),(vert.pos(base)-pivot.pos(base)).size());
                    }
                    gap=std::min(gap,lo-last);last=hi;++bands;
                }
                if(bands!=3 || gap<1 || m.m5>1 || d.player.visible().hidden[s])return false;
                straps+=FString::Printf(TEXT("%d,%d,%d,%d,%.5f,%.7f,%u,%d\n"),v,int(level),s,bands,gap,m.m5,
                    d.player.visible().hidden[s],d.probes);
            }
        }
        auto edge=items[8]->fit.profile;
        Fit wrong;
        if(edge.leg[0].pitch!=r.maxPitch)return false;
        edge.leg[0].pitch+=1;
        auto reason=calibrate(r,edge,wrong);
        if(reason!="left.footPitchDeg")return false;
        limits+=FString::Printf(TEXT("%d,%s,%.1f,%.1f,%.1f,%.1f,%s,%s\n"),v,UTF8_TO_TCHAR(r.id.c_str()),
            edge.leg[0].ankleZ,edge.rear,r.maxPitch,r.maxPitch+1,UTF8_TO_TCHAR(reason.c_str()),
            v>=6?TEXT("INCOMPATIBLE_RIG"):TEXT("articulated"));
        if(!player.BindRig(r,items[0]) || player.visible().foot[0].surface)return false;
        if(previous) {
            auto& prev=previous->fit.profile;
            auto ticket=player.RequestEquip(prev.id,prev.revision);
            if(!player.Complete(ticket.id,previous))return false;
            Input input;input.id=1;input.dt=1./60;input.pose=r.rest;
            Plan plan;Ground ground;ground.id=1;
            if(!player.PrepareFrame(input,plan) || !player.CommitFrame(input,plan,ground) ||
                player.visible().reason!="InvalidResource" || player.visible().shoe!=items[0])return false;
        }
        previous=items[1];
        for(int n=1;n<9;++n)for(int hz:{30,60,120}) {
            if(!player.BindRig(r,items[0]))return false;
            auto& profile=items[n]->fit.profile;
            heeltest::Track tracks[2][2];
            Ground g;
            for(auto& side:g.hit)for(auto& hit:side) {hit.surface=1;hit.normal={0,0,1};hit.material="Tile";}
            for(int phase=0;phase<4;++phase) {
                heeltest::Observation m;
                double ankleError=0;
                for(int k=0;k<hz;++k) {
                    int frame=phase*hz+k;
                    double u=double(k)/hz;
                    if(!frame || (phase==3 && k==hz/2)) {
                        auto ticket=player.RequestEquip(profile.id,profile.revision);
                        if(!player.Complete(ticket.id,items[n]))return false;
                    }
                    if(phase==3 && !k)player.Unequip();
                    int active=phase==3 && k<hz/2?0:n;
                    Input f;f.pose=r.rest;f.id=g.id=frame+1;f.dt=1./hz;
                    double x=phase==0?0:phase==1?u*260:260;
                    for(auto& b:f.pose)b.p.x+=x;
                    if(phase==2)f.scene.maxPelvisZ=r.rest[Pelvis].p.z-250*std::sin(u*std::numbers::pi);
                    bool planted[2]{};
                    for(int s=0;s<2;++s) {
                        double q=phase==0?0:phase==1?std::clamp(u*2-s,0.,1.):1;
                        planted[s]=q==0 || q==1;
                        int a=hip(s)+2;
                        for(int j=a;j<=a+1;++j) {
                            f.pose[j].p.x+=260*q-x;
                            f.pose[j].p.z+=90*std::sin(q*std::numbers::pi);
                        }
                        if(planted[s])f.legs[s].curves={1,1,0};
                    }
                    Plan plan;
                    why=FString::Printf(TEXT("profile %d %d %d %d"),v,n,hz,frame);
                    if(!player.PrepareFrame(f,plan) || !player.CommitFrame(f,plan,g))return false;
                    auto& o=player.visible();auto& p=o.pose;
                    if(heeltest::bindingError(r,p)>heeltest::MaxBindingMm){why+=TEXT(" leg binding");return false;}
                    if(o.limited || !o.reason.empty()){why+=UTF8_TO_TCHAR(o.reason.c_str());return false;}
                    if(v>=3)ref.binding.publish(p,published);
                    for(int s=0;s<2;++s) {
                        auto& mesh=meshes[2*active+s];auto& fit=items[active]->fit;
                        int h=hip(s),a=h+2;
                        if(o.shoe!=items[active] || o.hidden[s]!=fit.profile.hide)m.m7=1;
                        if(v>=3 && (published[ref.binding.source[a]].p-p[a].p).size()>.001)return false;
                        if(v>=6 && std::abs((p[a].q.inverse()*p[a+1].q).w)<.999999)return false;
                        for(int j=h+1;j<=a+1;++j)m.segment(p[j-1].p,p[j].p,(r.rest[j].p-r.rest[j-1].p).size());
                        for(int j=0;j<2;++j)tracks[s][j].sample(m,planted[s],o.foot[s].down[j],
                            mesh.marker(j,p),{},V{},{0,0,1},active);
                        if(!phase) {
                            constexpr double rises[]={0,20,80,130,80,80,80,80,155};
                            double target=r.ankleZ+rises[n]-(n==8 && v>=3?15:0);
                            ankleError=std::max(ankleError,std::abs(p[a].p.z-target));
                        }
                        for(auto& part:mesh.parts) {
                            V at=part.vertices.front().pos(p),base=part.vertices.front().pos(fit.calibrated);
                            for(auto& vert:part.vertices) {
                                auto point=vert.pos(p);
                                if(part.sole)m.depth(point,{},V{0,0,1});
                                if(part.rigid)m.rigid(at,point,(vert.pos(fit.calibrated)-base).size());
                            }
                        }
                    }
                }
                data+=FString::Printf(TEXT("%d,%s,%d,%d,%d,%.7f,%.7f,%.7f,%.7f,%.7f,%d,%.7f,%.1f,%s,%d\n"),
                    v,variants::Styles[n],hz,phase,hz,m.m1,m.m2,m.m3,m.m5,m.m6,m.m7,ankleError,
                    profile.leg[0].pitch,UTF8_TO_TCHAR(profile.model.c_str()),profile.revision);
                if(!m.pass() || ankleError>1){why+=data.Right(120);return false;}
            }
        }
    }
    return save(TEXT("fit.csv"),data) && save(TEXT("limits.csv"),limits) &&
        save(TEXT("straps.csv"),straps) && save(TEXT("geometry.json"),geometry+TEXT("}"));
}

#include "WalkLab.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace {
using Obj=TSharedPtr<FJsonObject>;
using Values=TArray<TSharedPtr<FJsonValue>>;
struct Pack {
    Values data;
    void put(double x) {data.Add(MakeShared<FJsonValueNumber>(x));}
    void point(hh::V v){put(v.x);put(v.y);put(v.z);}
    void rotation(hh::Q q){put(q.x);put(q.y);put(q.z);put(q.w);}
    void pose(const hh::Pose& p){for(auto& t:p){point(t.p);rotation(t.q);}}
};
struct Unpack {
    const Values& data;
    int at=0;
    double get(){return data[at++]->AsNumber();}
    hh::V point(){return {get(),get(),get()};}
    hh::Q rotation(){return {get(),get(),get(),get()};}
    hh::Pose pose(){
        hh::Pose p;
        for(auto& t:p)t={point(),rotation()};
        return p;
    }
};
}
void FWalkLab::RecordFrame(const Input& f,const Ground& ground,int request) {
    auto obj=MakeShared<FJsonObject>();
    obj->SetNumberField(TEXT("frame"),double(f.id));
    obj->SetNumberField(TEXT("dt"),f.dt);
    obj->SetNumberField(TEXT("request"),request);
    obj->SetNumberField(TEXT("style"),f.style);
    Pack base,weights,contacts,expected;
    base.pose(f.pose);base.rotation(f.heading);
    for(int s=0;s<2;++s) {
        weights.put(f.clothing[s]);
        for(double w:f.legs[s].curves)weights.put(w);
        for(auto& hit:ground.hit[s]) {
            contacts.put(double(hit.surface));
            contacts.point(hit.transform.p);contacts.rotation(hit.transform.q);
            contacts.point(hit.point);contacts.point(hit.normal);
            contacts.data.Add(MakeShared<FJsonValueString>(UTF8_TO_TCHAR(hit.material.c_str())));
        }
    }
    const auto& result=Visible();
    expected.pose(result.pose);
    expected.put(Index(result));expected.put(int(result.event));expected.put(double(result.ticket));
    for(int s=0;s<2;++s) {
        expected.put(result.hidden[s]);expected.put(result.foot[s].phase);expected.put(result.foot[s].pivot);
    }
    obj->SetArrayField(TEXT("pose_heading"),base.data);obj->SetArrayField(TEXT("mask_HBT"),weights.data);
    obj->SetArrayField(TEXT("hits"),contacts.data);obj->SetArrayField(TEXT("result"),expected.data);
    if(Course) {
        const auto& ctx=f.scene;
        obj->SetNumberField(TEXT("mode"),int(ctx.mode));
        obj->SetNumberField(TEXT("t"),ctx.time);
        obj->SetNumberField(TEXT("pelvisLimit"),ctx.maxPelvisZ);
        obj->SetNumberField(TEXT("pelvisMin"),Hero->config.minPelvis);
        obj->SetBoolField(TEXT("critical"),ctx.critical);
        obj->SetBoolField(TEXT("teleport"),f.teleport);
        obj->SetBoolField(TEXT("sound"),f.soundAvailable);
        obj->SetStringField(TEXT("reason"),UTF8_TO_TCHAR(result.reason.c_str()));
        auto goal=[&](const TCHAR* key,const hh::motion::Goal& g) {
            Pack x;x.put(int(g.bone));x.point(g.marker);x.point(g.frame.p);x.rotation(g.frame.q);
            x.point(g.local);x.put(g.weight);x.put(g.tolerance);x.put(g.start);x.put(g.end);
            x.data.Add(MakeShared<FJsonValueString>(UTF8_TO_TCHAR(g.id.c_str())));
            obj->SetArrayField(key,x.data);
        };
        goal(TEXT("action"),ctx.action);goal(TEXT("seat"),ctx.seat);
        Pack extra;
        extra.point(ctx.arm.spine);extra.point(ctx.arm.shoulder);extra.put(ctx.arm.upper);extra.put(ctx.arm.lower);
        for(auto& side:ground.hit)for(auto& hit:side) {
            extra.point(hit.halfBox);extra.put(hit.moving);extra.put(hit.allowed);
        }
        extra.point(result.interaction.hand.p);extra.point(result.interaction.elbow);
        extra.put(result.interaction.success);extra.put(result.residual);extra.put(result.deferred);
        extra.put(double(result.events.size()));
        obj->SetArrayField(TEXT("arm_boxes_result"),extra.data);
    }
    Frames.Add(MakeShared<FJsonValueObject>(obj));
}
bool FWalkLab::Replay(const FString& trial,int samples) {
    // T07 always starts from a newly bound barefoot character, with an empty contact history.
    Obj root=MakeShared<FJsonObject>();
    root->SetStringField(TEXT("build"),TEXT("HeelLab Win64 Development 5.8.4 CL58902052"));
    root->SetStringField(TEXT("rig"),UTF8_TO_TCHAR(Lab.Rig.id.c_str()));
    root->SetStringField(TEXT("context"),Course?trial:TEXT("WalkRoot barefoot L0 world_mm authored grounded no_teleport"));
    root->SetStringField(TEXT("initial"),TEXT("barefoot@1 empty history"));
    Values catalog;
    for(const auto& item:Items) {
        const auto& p=item->fit.profile;
        catalog.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s@%d/%s"),
            UTF8_TO_TCHAR(p.id.c_str()),p.revision,UTF8_TO_TCHAR(p.model.c_str()))));
    }
    FString file=Path/FString::Printf(TEXT("replay-%d.json"),Hz);
    if(Course)file=Path/FString::Printf(TEXT("course-%d-%s.json"),Hz,*trial);
    FString text;
    if(!Frames.IsEmpty()) {
        root->SetArrayField(TEXT("profiles"),catalog);
        root->SetArrayField(TEXT("frames"),Frames);
        auto writer=TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&text);
        if(!FJsonSerializer::Serialize(root.ToSharedRef(),writer) ||
           !FFileHelper::SaveStringToFile(text,*file,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))return false;
        Frames.Reset();text.Reset();
    }
    auto schema=root;root.Reset();
    // From here no traces, animation components, streamed assets or live controller are consulted.
    if(!FFileHelper::LoadFileToString(text,*file) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(text),root) || !root)return false;
    for(auto key:{TEXT("build"),TEXT("context"),TEXT("initial"),TEXT("rig")})
        if(root->GetStringField(key)!=schema->GetStringField(key))return false;
    const auto& refs=root->GetArrayField(TEXT("profiles"));
    if(refs.Num()!=catalog.Num())return false;
    for(int i=0;i<refs.Num();++i)if(refs[i]->AsString()!=catalog[i]->AsString())return false;
    Player playback;
    if(!playback.BindRig(Lab.Rig,Items[0]) || root->GetArrayField(TEXT("frames")).Num()!=(Course?samples:2*Hz+1))return false;
    for(auto& record:root->GetArrayField(TEXT("frames"))) {
        if(record->Type!=EJson::Object)return false;
        auto row=record->AsObject();
        int request=row->GetIntegerField(TEXT("request"));
        if(request>=0 && !(Course && request==0)) {
            if(request>=4)return false;
            const auto& profile=Items[request]->fit.profile;
            auto ticket=playback.RequestEquip(profile.id,profile.revision);
            if(!playback.Complete(ticket.id,Items[request]))return false;
        }
        Unpack base{row->GetArrayField(TEXT("pose_heading"))},weights{row->GetArrayField(TEXT("mask_HBT"))},
            contacts{row->GetArrayField(TEXT("hits"))},expected{row->GetArrayField(TEXT("result"))};
        if(base.data.Num()!=74 || weights.data.Num()!=8 || contacts.data.Num()!=150 || expected.data.Num()!=79)return false;
        Input f;f.id=row->GetIntegerField(TEXT("frame"));f.dt=row->GetNumberField(TEXT("dt"));
        f.source.shoe=Items[0];f.style=row->GetNumberField(TEXT("style"));
        f.pose=base.pose();f.heading=base.rotation();
        Ground ground;ground.id=f.id;
        for(int s=0;s<2;++s) {
            f.clothing[s]=uint32(weights.get());
            for(auto& w:f.legs[s].curves)w=weights.get();
            for(auto& hit:ground.hit[s]) {
                hit.surface=uint64(contacts.get());hit.transform={contacts.point(),contacts.rotation()};
                hit.point=contacts.point();hit.normal=contacts.point();
                hit.material=TCHAR_TO_UTF8(*contacts.data[contacts.at++]->AsString());
            }
        }
        if(Course) {
            auto& ctx=f.scene;
            f.character=17;
            ctx.mode=hh::motion::Mode(row->GetIntegerField(TEXT("mode")));
            ctx.time=row->GetNumberField(TEXT("t"));
            ctx.maxPelvisZ=row->GetNumberField(TEXT("pelvisLimit"));
            playback.config.minPelvis=row->GetNumberField(TEXT("pelvisMin"));
            ctx.critical=row->GetBoolField(TEXT("critical"));
            f.teleport=row->GetBoolField(TEXT("teleport"));
            f.soundAvailable=row->GetBoolField(TEXT("sound"));
            auto goal=[&](const TCHAR* key,hh::motion::Goal& g) {
                Unpack x{row->GetArrayField(key)};
                if(x.data.Num()!=19)return false;
                g.bone=hh::motion::Effector(int(x.get()));g.marker=x.point();g.frame={x.point(),x.rotation()};
                g.local=x.point();g.weight=x.get();g.tolerance=x.get();g.start=x.get();g.end=x.get();
                g.id=TCHAR_TO_UTF8(*x.data[x.at]->AsString());return true;
            };
            if(!goal(TEXT("seat"),ctx.seat) || !goal(TEXT("action"),ctx.action))return false;
            Unpack extra{row->GetArrayField(TEXT("arm_boxes_result"))};
            if(extra.data.Num()!=68)return false;
            ctx.arm={extra.point(),extra.point(),extra.get(),extra.get()};
            for(auto& side:ground.hit)for(auto& hit:side) {
                hit.halfBox=extra.point();hit.moving=extra.get()!=0;hit.allowed=extra.get()!=0;
            }
            if(trial.StartsWith(TEXT("materials-")) && (ctx.time==3 || ctx.time==3.5))
                playback.Restore(playback.Save(),ctx.time==3?Items[1]:Asset{});
        }
        Plan plan;
        if(!playback.PrepareFrame(f,plan))return false;
        if(!playback.CommitFrame(f,plan,ground) && (!Course || !playback.PrepareFrame(f,plan) ||
            !playback.CommitFrame(f,plan,ground)))return false;
        auto& got=playback.visible();auto ref=expected.pose();
        if(Course) {
            Unpack extra{row->GetArrayField(TEXT("arm_boxes_result")),58};
            ReplayMax=FMath::Max(ReplayMax,(extra.point()-got.interaction.hand.p).size());
            ReplayMax=FMath::Max(ReplayMax,(extra.point()-got.interaction.elbow).size());
            if(extra.get()!=double(got.interaction.success) || std::abs(extra.get()-got.residual)>.001 ||
                extra.get()!=double(got.deferred) || extra.get()!=double(got.events.size()) ||
                row->GetStringField(TEXT("reason"))!=UTF8_TO_TCHAR(got.reason.c_str()))return false;
        }
        for(int j=0;j<hh::Count;++j) {
            ReplayMax=FMath::Max(ReplayMax,(got.pose[j].p-ref[j].p).size());
            if(std::abs((got.pose[j].q*ref[j].q.inverse()).w)<.99999)return false;
        }
        if(Index(got)!=int(expected.get()) || int(got.event)!=int(expected.get()) || got.ticket!=uint64(expected.get()))return false;
        for(int s=0;s<2;++s)
            if(got.hidden[s]!=uint32(expected.get()) || int(got.foot[s].phase)!=int(expected.get()) ||
               got.foot[s].pivot!=int(expected.get()))return false;
    }
    return ReplayMax<=.1;
}

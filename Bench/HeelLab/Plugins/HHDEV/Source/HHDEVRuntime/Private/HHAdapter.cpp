#include "HHAdapter.h"
#include "Engine/SkeletalMesh.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"

namespace hh {
bool ReadRig(const USkeletalMesh& Mesh,const FString& Revision,Rig& Out,FString& Error) {
    const auto& Ref=Mesh.GetRefSkeleton();
    const TCHAR* Names[]={TEXT("root"),TEXT("pelvis"),TEXT("thigh_l"),TEXT("calf_l"),
        TEXT("foot_l"),TEXT("ball_l"),TEXT("thigh_r"),TEXT("calf_r"),TEXT("foot_r"),TEXT("ball_r")};
    Rig R;
    R.id=TCHAR_TO_UTF8(*Revision);
    for(int j=0;j<Count;++j) {
        int idx=Ref.FindBoneIndex(Names[j]);
        if(idx==INDEX_NONE) { Error=FString(TEXT("Missing bone: "))+Names[j]; return false; }
        R.index[j]=idx;
        R.parent[j]=Ref.GetParentIndex(idx);
        FTransform T=Ref.GetRefBonePose()[idx];
        for(int p=R.parent[j];p>=0;p=Ref.GetParentIndex(p)) T*=Ref.GetRefBonePose()[p];
        if(!T.GetScale3D().Equals(FVector::OneVector,1.e-5)) { Error=TEXT("Expected unit bind scale");return false; }
        T*=FTransform(FRotator(0,-90,0));
        auto Qn=T.GetRotation();
        R.rest[j]={core(T.GetTranslation()),reflect({Qn.X,Qn.Y,Qn.Z,Qn.W})};
    }
    const auto Why=validate(R,R.id);
    if(!Why.empty()) { Error=UTF8_TO_TCHAR(Why.c_str());return false; }
    Out=std::move(R);
    return true;
}

namespace {
using Object=TSharedPtr<FJsonObject>;
using Values=TArray<TSharedPtr<FJsonValue>>;
struct Reader {
    FString Source;
    FString& Error;
    bool Fail(const FString& Path,const TCHAR* Expected) {
        if(Error.IsEmpty()) Error=Source+TEXT(" | ")+Path+TEXT(" | missing or invalid, expected ")+Expected;
        return false;
    }
    bool Number(const Object& O,const TCHAR* Key,double& N,const FString& Prefix=TEXT("")) {
        auto V=O->TryGetField(Key);
        return (V && V->Type==EJson::Number && V->TryGetNumber(N) && FMath::IsFinite(N))
            || Fail(Prefix+Key,TEXT("finite number"));
    }
    bool String(const Object& O,const TCHAR* Key,std::string& S) {
        auto V=O->TryGetField(Key);
        if(!V || V->Type!=EJson::String || V->AsString().TrimStartAndEnd().IsEmpty()) return Fail(Key,TEXT("nonempty string"));
        S=TCHAR_TO_UTF8(*V->AsString());
        return true;
    }
    bool Bool(const Object& O,const TCHAR* Key,bool& B) {
        auto V=O->TryGetField(Key);
        return (V && V->Type==EJson::Boolean && V->TryGetBool(B)) || Fail(Key,TEXT("boolean"));
    }
    bool ReadSide(const Object& O,const TCHAR* Key,Side& D) {
        const Object* S=nullptr;
        if(!O->TryGetObjectField(Key,S)) return Fail(Key,TEXT("side object"));
        FString P=FString(Key)+TEXT(".");
        if(!Number(*S,TEXT("ankleZMm"),D.ankleZ,P) || D.ankleZ<=0) return Fail(P+TEXT("ankleZMm"),TEXT("> 0"));
        if(!Number(*S,TEXT("footPitchDeg"),D.pitch,P) || !Number(*S,TEXT("toePitchDeg"),D.toe,P)) return false;
        const Object* M=nullptr;
        if(!(*S)->TryGetObjectField(TEXT("markers"),M)) return Fail(P+TEXT("markers"),TEXT("marker object"));
        P+=TEXT("markers.");
        if((*M)->HasField(TEXT("Bi")) || (*M)->HasField(TEXT("Bo"))) D.count=5;
        const TCHAR* Keys[]={TEXT("H"),TEXT("B"),TEXT("T"),TEXT("Bi"),TEXT("Bo")};
        for(int i=0;i<D.count;++i) {
            const Values* A=nullptr;
            if(!(*M)->TryGetArrayField(Keys[i],A) || A->Num()!=3) return Fail(P+Keys[i],TEXT("[x,y,z]"));
            double xyz[3];
            for(int j=0;j<3;++j) {
                const auto& Val=(*A)[j];
                if(Val->Type!=EJson::Number || !Val->TryGetNumber(xyz[j]) || !FMath::IsFinite(xyz[j]))
                    return Fail(P+Keys[i]+FString::Printf(TEXT("[%d]"),j),TEXT("finite coordinate"));
            }
            D.markers[i]={xyz[0],xyz[1],xyz[2]};
            if(i!=2 && FMath::Abs(xyz[2])>1) return Fail(P+Keys[i],TEXT("abs(z) <= 1 mm"));
            if(i==2 && xyz[2]<-1) return Fail(P+Keys[i],TEXT("z >= -1 mm"));
        }
        if(!(D.markers[0].x<D.markers[1].x && D.markers[1].x<D.markers[2].x))
            return Fail(P+TEXT("B"),TEXT("H.x < B.x < T.x"));
        return true;
    }
};
}

bool Parse(const FString& Text,const FString& File,Profile& Out,FString& Error) {
    Error.Reset();
    Reader R{File,Error};
    Object O;
    const auto Input=TJsonReaderFactory<>::Create(Text);
    if(!FJsonSerializer::Deserialize(Input,O) || !O) return R.Fail(TEXT("$"),TEXT("JSON object"));
    Profile P;
    if(!R.String(O,TEXT("id"),P.id)) return false;
    R.Source=UTF8_TO_TCHAR(P.id.c_str());
    double V=0;
    if(!R.Number(O,TEXT("schemaVersion"),V) || V!=1) return R.Fail(TEXT("schemaVersion"),TEXT("1"));
    if(!R.Number(O,TEXT("revision"),V) || V<1 || V>MAX_int32 || std::floor(V)!=V) return R.Fail(TEXT("revision"),TEXT("positive integer"));
    P.revision=int(V);
    std::string Sole;
    if(!R.String(O,TEXT("model"),P.model) || !R.String(O,TEXT("rig"),P.rig) ||
       !R.String(O,TEXT("type"),P.type) || !R.String(O,TEXT("sole"),Sole)) return false;
    if(P.type!="flat" && P.type!="stiletto" && P.type!="platform" && P.type!="boot" && P.type!="wedge" &&
       P.type!="open" && P.type!="extreme") return R.Fail(TEXT("type"),TEXT("supported shoe type"));
    if(Sole!="rigid" && Sole!="flexible") return R.Fail(TEXT("sole"),TEXT("rigid or flexible"));
    P.flexible=Sole=="flexible";
    if(!R.Number(O,TEXT("frontStackMm"),P.front) || P.front<0) return R.Fail(TEXT("frontStackMm"),TEXT(">= 0"));
    if(!R.Number(O,TEXT("rearStackMm"),P.rear) || P.rear<P.front) return R.Fail(TEXT("rearStackMm"),TEXT(">= frontStackMm"));
    if(!R.Number(O,TEXT("horizontalRunMm"),P.run) || P.run<=0) return R.Fail(TEXT("horizontalRunMm"),TEXT("> 0"));
    bool Symmetric=false;
    if(!R.Bool(O,TEXT("symmetric"),Symmetric) || !R.Bool(O,TEXT("requiresToes"),P.requiresToes)) return false;
    if(!R.ReadSide(O,TEXT("left"),P.leg[0])) return false;
    if(Symmetric) {
        P.leg[1]=P.leg[0];
        for(auto& Point:P.leg[1].markers) Point.y*=-1;
    } else if(!R.ReadSide(O,TEXT("right"),P.leg[1])) return false;
    if(P.leg[0].ankleZ!=P.leg[1].ankleZ) return R.Fail(TEXT("right.ankleZMm"),TEXT("same height as left"));
    if(O->HasField(TEXT("sound")) && !R.String(O,TEXT("sound"),P.sound)) return false;
    if(O->HasField(TEXT("postureWeight")) && (!R.Number(O,TEXT("postureWeight"),P.style) || P.style<0 || P.style>1))
        return R.Fail(TEXT("postureWeight"),TEXT("0..1"));
    const Values* Hide=nullptr;
    if(!O->TryGetArrayField(TEXT("hide"),Hide)) return R.Fail(TEXT("hide"),TEXT("array of regions"));
    const TMap<FString,uint32> Regions={{TEXT("toes"),Toes},{TEXT("forefoot"),Forefoot},{TEXT("heel"),Heel},
        {TEXT("ankle"),Ankle},{TEXT("calfLow"),CalfLow},{TEXT("calfHigh"),CalfHigh}};
    for(int i=0;i<Hide->Num();++i) {
        const auto& Val=(*Hide)[i];
        const uint32* Region=Val->Type==EJson::String?Regions.Find(Val->AsString()):nullptr;
        if(!Region) return R.Fail(FString::Printf(TEXT("hide[%d]"),i),TEXT("known region"));
        P.hide|=*Region;
    }
    Out=std::move(P);
    return true;
}

bool Catalog::Install(const FString& Text,const FString& File,const Rig& RigData,
    const TSet<FString>& AvailableModels,FString& Error) {
    Profile P;
    if(!Parse(Text,File,P,Error)) return false;
    Reader R{UTF8_TO_TCHAR(P.id.c_str()),Error};
    if(RigData.id.starts_with("LabB.Fixed.") && (P.requiresToes || P.flexible ||
       P.leg[0].toe!=0 || P.leg[1].toe!=0))
        return R.Fail(TEXT("requiresToes"),TEXT("INCOMPATIBLE_RIG: fixed form, rigid sole and zero toe pitch"));
    if(!AvailableModels.Contains(UTF8_TO_TCHAR(P.model.c_str()))) return R.Fail(TEXT("model"),TEXT("registered model@revision"));
    Fit NewFit;
    auto Why=calibrate(RigData,P,NewFit);
    if(!Why.empty()) {
        FString Path=UTF8_TO_TCHAR(Why.c_str());
        FString Expected=UTF8_TO_TCHAR(RigData.id.c_str());
        if(Path.EndsWith(TEXT("PitchDeg"))) {
            bool Toe=Path.Contains(TEXT("toePitch"));
            Expected=FString::Printf(TEXT("%.1f..%.1f deg"),Toe?RigData.minToe:RigData.minPitch,
                Toe?RigData.maxToe:RigData.maxPitch);
        }
        return R.Fail(Path,*Expected);
    }
    Entries.Add(R.Source,MoveTemp(NewFit));
    return true;
}
} // namespace hh

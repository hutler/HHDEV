#include "HeelCatalogCommandlet.h"
#include "Variants.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

bool variants::load(const Reference& ref,int style,hh::Fit& fit,FString& why) {
    if(style==0)return hh::calibrate(ref.rig,ref.bare(),fit).empty();
    FString path=FPaths::ProjectDir()/TEXT("Profiles/Variants")/
        FString::Printf(TEXT("%d-%s.json"),ref.variant,Styles[style]);
    FString text;
    if(!FFileHelper::LoadFileToString(text,*path)){why=path;return false;}
    hh::Catalog catalog;hh::Profile p;
    if(!catalog.Install(text,path,ref.rig,registered(),why) || !hh::Parse(text,path,p,why))return false;
    fit=*catalog.Find(UTF8_TO_TCHAR(p.id.c_str()));
    return fit.profile.model==Models[style];
}

UHeelCatalogCommandlet::UHeelCatalogCommandlet() {
    IsClient=false;IsServer=false;IsEditor=true;LogToConsole=true;
}
int32 UHeelCatalogCommandlet::Main(const FString& params) {
    FString path,report;
    if(!FParse::Value(*params,TEXT("Catalog="),path) || !FParse::Value(*params,TEXT("Report="),report))return 2;
    TArray<FString> files;
    IFileManager::Get().FindFilesRecursive(files,*path,TEXT("*.json"),true,false);
    if(files.IsEmpty())return 2;
    files.Sort();
    auto* mesh=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    hh::Rig native;FString why;
    if(!mesh || !hh::ReadRig(*mesh,TEXT("Quinn@58902052"),native,why))return 2;
    variants::Reference refs[9];
    for(int v=0;v<9;++v)if(!refs[v].build(q65::reference(native),v))return 2;
    auto models=variants::registered();
    FString rows=TEXT("file\tprofile\trevision\trig\tstatus\tdetail\n");
    int failures=0;
    TMap<FString,int> seen;
    for(auto& file:files) {
        hh::Profile profile;
        FString text,note;
        bool ok=FFileHelper::LoadFileToString(text,*file);
        if(!ok)note=TEXT("IO error");
        if(ok)ok=hh::Parse(text,file,profile,note);
        FString key=UTF8_TO_TCHAR(profile.id.c_str());
        if(ok) {
            const auto* ref=std::find_if(std::begin(refs),std::end(refs),[&](const auto& r){return r.rig.id==profile.rig;});
            if(ref==std::end(refs)){note=TEXT("rig | unknown revision");ok=false;}
            else {
                hh::Catalog catalog;
                ok=catalog.Install(text,file,ref->rig,models,note);
                if(ok && profile.sound.empty())note=TEXT("sound | material fallback");
                FString identity=key+TEXT("/")+UTF8_TO_TCHAR(profile.rig.c_str());
                if(ok && seen.Contains(identity)) {
                    note=seen[identity]==profile.revision?TEXT("id | duplicate"):TEXT("revision | conflicting catalog entries");
                    ok=false;
                }
                if(ok)seen.Add(identity,profile.revision);
            }
        }
        failures+=!ok;
        auto clean=[](FString value){return value.Replace(TEXT("\t"),TEXT(" ")).Replace(TEXT("\n"),TEXT(" ")).Replace(TEXT("\r"),TEXT(" "));};
        rows+=FString::Printf(TEXT("%s\t%s\t%d\t%s\t%s\t%s\n"),*clean(FPaths::GetCleanFilename(file)),
            *clean(key),profile.revision,*clean(UTF8_TO_TCHAR(profile.rig.c_str())),
            ok?(note.IsEmpty()?TEXT("PASS"):TEXT("WARN")):TEXT("FAIL"),*clean(note));
    }
    if(!FFileHelper::SaveStringToFile(rows,*report,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))return 2;
    UE_LOG(LogTemp,Display,TEXT("HH catalog %d checked, %d rejected"),files.Num(),failures);
    return failures?1:0;
}

#pragma once
#include "WalkLab.h"

class FCourse {
    FWalkLab& W;
    struct Pad {
        hh::Transform top;
        double x,y;
        class UBoxComponent* body;
        FString material;
        void Move(hh::Transform at);
        bool Contains(hh::V v)const;
    };
    TArray<Pad> Ground;
    Pad Add(hh::Transform at,double x,double y,const TCHAR* name,bool mobile=false);
    Pad Button{},Chair{},Pedal{},Ceiling{},Cover{};
    class UCapsuleComponent* Capsule=nullptr;
    class UCameraComponent* Camera=nullptr;
    class UBoxComponent* Bones[3]{};
    hh::motion::ArmRig Arm;
    double Finger=0;
    heeltest::Track Contact[2][2];
    int Run=0,Frame=-5,Hz=60,Shots=0;
    int Variant=-1;
    TArray<TWeakObjectPtr<UPrimitiveComponent>> Supports;
    hh::Rig Base;
    FString MatrixHeader;
    bool Configure();
    FString Data,Events,Volumes,Failure,Phase;
    struct GameState {
        double speed=600,stamina=100,hearingRadius=1600;
    } Game;
    bool Sample();
    bool Save();
public:
    explicit FCourse(FWalkLab& w):W(w){}
    bool Start(class USkeletalMesh& mesh);
    void Tick(float dt);
    void Draw(class AHUD& hud);
};

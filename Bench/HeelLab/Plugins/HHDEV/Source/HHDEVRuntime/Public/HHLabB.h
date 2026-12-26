#pragma once
#include "HHFit.h"
#include <vector>

// External joints are stored in hierarchy order. Extra nodes can lie between
// mapped joints. A fixed shoe uses a derived point, never a writable toe bone.
namespace hh::labb {
struct Node { std::string name; int parent; Transform local; };
using Skeleton=std::vector<Node>;
struct Binding {
    Rig rig;
    std::array<int,Count> source{};
    bool articulated=false;
    static constexpr const char* names[Count]={"origin","seat","L_femur","L_tibia","L_talus","L_digit",
        "R_femur","R_tibia","R_talus","R_digit"};
    std::string read(const Skeleton& nodes,std::string id,V fixedTip,bool needDigits) {
        *this={};source.fill(-1);
        std::vector<Transform> world;
        for(int i=0;i<int(nodes.size());++i) {
            const auto& n=nodes[i];
            if(n.parent>=i || n.parent< -1 || !n.local.q.valid() || !n.local.p.finite())return "INCOMPATIBLE_RIG";
            auto base=n.parent<0?Transform{}:world[n.parent];
            world.push_back({base.point(n.local.p),base.q*n.local.q});
            for(int j=0;j<Count;++j)if(n.name==names[j]) {
                if(source[j]>=0)return "INCOMPATIBLE_RIG";
                source[j]=i;
            }
        }
        if((source[ToeL]<0)!=(source[ToeR]<0))return "INCOMPATIBLE_RIG";
        articulated=source[ToeL]>=0;
        rig.id=std::move(id);
        for(int j=0;j<Count;++j) {
            int i=source[j],parent=Parents[j];
            if(i<0) {
                if(needDigits || (j!=ToeL && j!=ToeR))return "INCOMPATIBLE_RIG";
                auto foot=rig.rest[parent];
                rig.rest[j]={foot.point(fixedTip),foot.q};
            } else {
                int k=nodes[i].parent;
                if(parent>=0) {
                    while(k>=0 && k!=source[parent])k=nodes[k].parent;
                    if(k<0)return "INCOMPATIBLE_RIG";
                } else if(k!=-1)return "INCOMPATIBLE_RIG";
                rig.rest[j]=world[i];
            }
            rig.index[j]=i<0?int(nodes.size())+j:i;
            rig.parent[j]=parent<0?-1:rig.index[parent];
        }
        return validate(rig,rig.id).empty()?"":"INCOMPATIBLE_RIG";
    }
    void publish(const Pose& solved,std::vector<Transform>& component)const {
        for(int j=0;j<Count;++j)if(source[j]>=0)component.at(source[j])=solved[j];
    }
};
} // namespace hh::labb

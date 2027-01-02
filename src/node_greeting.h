#pragma once
#include "skateboard/core/node_link.h"
#include "node_roles.h"

// The answer to a Hello that used the key and may be an old one said again by somebody else (NodeDoor::heldUnproven): a
// node that has not yet said this board's call since the board started. It gets a short plan of its own, so that it is back
// within seconds, and the answer gives it the call. Until it says that, it has no place among the nodes, no share of the
// channels and no role: a recording never does.
namespace lookout::greeting {
inline skateboard::core::nodelink::Plan plan(const skateboard::core::nodelink::Status& said) {
    skateboard::core::nodelink::Plan p;p.active=false;
    if(!said.channels && said.build>=NodeRoles::firstBuild)p.bluetooth=true;        // It is on Bluetooth: left at that.
    else {p.count=2;p.channels[0]=6;p.channels[1]=11;}
    return p;
}
}

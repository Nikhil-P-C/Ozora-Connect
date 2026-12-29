// link/Link.h - finding the other phone and joining it. Android: Wi-Fi Direct. Desktop: a loopback stand-in.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "net/Session.h"

namespace om {

struct Peer { std::string id, name; bool busy = false, invited = false, joined = false; };

struct LinkState {
    bool ready = true;                  // radio on and permissions granted
    bool scanning = false, connecting = false, connected = false;
    bool owner = false;                 // Wi-Fi Direct group owner (waits for the other phone to say hello)
    std::string ownerIp;
    std::string error;                  // shown on the radar when not empty
};

class Link {
public:
    virtual ~Link() = default;
    virtual void scan() = 0;
    virtual void connect(const std::string& id, bool preferRange) = 0;   // preferRange: ask for 2.4 GHz
    virtual void disconnect() = 0;      // leaves the group / cancels an invitation
    virtual void update(float dt) { (void)dt; }
    virtual LinkState state() = 0;
    virtual std::vector<Peer> peers() = 0;
    virtual std::string selfName() = 0;
    virtual void fixPermissions() {}
    // ports and peer address for the session, once state().connected
    virtual oz::SessionConfig sessionConfig() = 0;
};

std::unique_ptr<Link> makeLink(const std::string& devName);

} // namespace om

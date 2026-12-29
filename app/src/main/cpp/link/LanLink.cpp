// link/LanLink.cpp - desktop development stand-in for Wi-Fi Direct: two copies of the app on one computer find each
// other with loopback broadcasts. Not part of the Android build.
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstdlib>
#include <map>
#include <random>
#include "core/Util.h"
#include "link/Link.h"

namespace om {
namespace {

constexpr uint16_t BEACON = 47127;

class LanLink : public Link {
public:
    explicit LanLink(const std::string& name) : m_name(name.empty() ? "DESKTOP" : name) {
        std::random_device rd;
        m_id = std::to_string(rd() % 1000000);
        m_port = uint16_t(47200 + rd() % 700);
        m_sock = socket(AF_INET, SOCK_DGRAM, 0);
        const int one = 1;
        setsockopt(m_sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        setsockopt(m_sock, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
        setsockopt(m_sock, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_ANY); a.sin_port = htons(BEACON);
        if (bind(m_sock, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) m_state.error = "PORT IN USE";
        fcntl(m_sock, F_SETFL, O_NONBLOCK);
    }
    ~LanLink() override { if (m_state.connected) send("BYE", m_other); close(m_sock); }

    void scan() override { m_state.scanning = true; m_beacon = 0; }
    void connect(const std::string& id, bool) override { m_other = id; m_state.connecting = true; send("REQ", id); }
    void disconnect() override {
        if (!m_other.empty()) send("BYE", m_other);
        m_state.connected = m_state.connecting = false; m_other.clear();
    }
    LinkState state() override { return m_state; }
    std::string selfName() override { return m_name; }
    std::vector<Peer> peers() override {
        std::vector<Peer> out;
        for (auto& kv : m_peers) out.push_back({kv.first, kv.second.name, false, kv.first == m_other && m_state.connecting, kv.first == m_other && m_state.connected});
        return out;
    }
    oz::SessionConfig sessionConfig() override {
        oz::SessionConfig c; c.localPort = m_port; c.name = m_name;
        if (!m_state.owner) { c.peerIp = "127.0.0.1"; c.peerPort = m_otherPort; }
        return c;
    }
    void update(float dt) override {
        m_beacon -= dt;
        if (m_beacon <= 0) { m_beacon = 0.5f; send("HERE", "*"); }
        for (auto it = m_peers.begin(); it != m_peers.end();)
            if ((it->second.age += dt) > 2) it = m_peers.erase(it); else ++it;
        char buf[256];
        for (ssize_t n; (n = recv(m_sock, buf, sizeof buf, 0)) > 0;) {
            const auto f = split(std::string(buf, size_t(n)), '|');          // OZB|type|from|to|name|port
            if (f.size() != 6 || f[0] != "OZB" || f[2] == m_id) continue;
            if (f[3] != "*" && f[3] != m_id) continue;
            const uint16_t port = uint16_t(std::atoi(f[5].c_str()));
            if (f[1] == "HERE") m_peers[f[2]] = {f[4], 0};
            else if (f[1] == "REQ" && !m_state.connected) { m_other = f[2]; m_otherPort = port; m_state.connected = m_state.owner = true; send("ACK", m_other); }
            else if (f[1] == "ACK" && f[2] == m_other) { m_otherPort = port; m_state.connected = true; m_state.connecting = m_state.owner = false; }
            else if (f[1] == "BYE" && f[2] == m_other) { m_state.connected = m_state.connecting = false; m_other.clear(); }
        }
    }

private:
    void send(const char* type, const std::string& to) {
        const std::string s = std::string("OZB|") + type + "|" + m_id + "|" + to + "|" + m_name + "|" + std::to_string(m_port);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(BEACON); inet_pton(AF_INET, "127.255.255.255", &a.sin_addr);
        sendto(m_sock, s.data(), s.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
    }
    struct Seen { std::string name; float age; };
    std::map<std::string, Seen> m_peers;
    std::string m_name, m_id, m_other;
    uint16_t m_port = 0, m_otherPort = 0;
    LinkState m_state;
    float m_beacon = 0;
    int m_sock = -1;
};

} // namespace

std::unique_ptr<Link> makeLink(const std::string& devName) { return std::make_unique<LanLink>(devName); }

} // namespace om

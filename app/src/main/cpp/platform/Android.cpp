// platform/Android.cpp - JNI. Android exposes Wi-Fi Direct only through its Java API, so OzoraConnectActivity forwards
// those calls. Every decision stays in C++.
#include <SDL3/SDL.h>
#include <jni.h>
#include <mutex>
#include "core/Util.h"
#include "link/Link.h"
#include "net/Session.h"
#include "platform/Platform.h"

namespace om {
namespace {

std::mutex g_mutex;                      // Java callbacks arrive on the Android UI thread
LinkState g_state;
std::vector<Peer> g_peers;
std::string g_self = "OZORA PHONE";

std::mutex g_sessionMutex;               // guards the session pointer only; Session has its own internal locking
oz::Session* g_session = nullptr;

// Calls `void name(sig)` on the activity from any thread.
template <typename... A> void javaCall(const char* name, const char* sig, A... args) {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    jobject act = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !act) return;
    jclass cls = env->GetObjectClass(act);
    jmethodID m = env->GetMethodID(cls, name, sig);
    if (m) env->CallVoidMethod(act, m, args...);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls); env->DeleteLocalRef(act);
}
std::string fromJava(JNIEnv* env, jstring s) {          // UTF-16 -> real UTF-8
    std::string out;
    if (!s) return out;
    const jsize n = env->GetStringLength(s);
    const jchar* c = env->GetStringChars(s, nullptr);
    for (jsize i = 0; i < n; ++i) {
        uint32_t cp = c[i];
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < n) cp = 0x10000 + ((cp - 0xD800) << 10) + (c[++i] - 0xDC00);
        out += utf8Encode(cp);
    }
    env->ReleaseStringChars(s, c);
    return out;
}

class WifiDirectLink : public Link {
public:
    void scan() override { javaCall("p2pScan", "()V"); }
    void connect(const std::string& id, bool preferRange) override {
        { std::lock_guard<std::mutex> l(g_mutex); g_state.connecting = true; g_state.error.clear(); }
        JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!env) return;
        jstring j = env->NewStringUTF(id.c_str());          // a MAC address: plain ASCII
        javaCall("p2pConnect", "(Ljava/lang/String;Z)V", j, static_cast<jboolean>(preferRange));
        env->DeleteLocalRef(j);
    }
    void disconnect() override { javaCall("p2pDisconnect", "()V"); }
    void fixPermissions() override { javaCall("askPermissions", "()V"); }
    LinkState state() override { std::lock_guard<std::mutex> l(g_mutex); return g_state; }
    std::vector<Peer> peers() override { std::lock_guard<std::mutex> l(g_mutex); return g_peers; }
    std::string selfName() override { std::lock_guard<std::mutex> l(g_mutex); return g_self; }
    oz::SessionConfig sessionConfig() override {
        const LinkState s = state();
        oz::SessionConfig c; c.name = selfName();
        if (!s.owner) c.peerIp = s.ownerIp;
        return c;
    }
};

} // namespace

std::unique_ptr<Link> makeLink(const std::string&) { return std::make_unique<WifiDirectLink>(); }

namespace platform {
void onCallState(oz::Call state, const std::string& peer) {   // peer: saved name or radio name
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env) return;
    std::string safe;
    for (size_t i = 0; i < peer.size(); i = utf8Next(peer, i))       // NewStringUTF rejects 4-byte characters
        safe += static_cast<unsigned char>(peer[i]) >= 0xF0 ? std::string("?") : peer.substr(i, utf8Next(peer, i) - i);
    jstring j = env->NewStringUTF(safe.c_str());
    javaCall("onCallState", "(ILjava/lang/String;)V", static_cast<jint>(state), j);
    env->DeleteLocalRef(j);
}
void onLink(bool connected) { javaCall("onLink", "(Z)V", static_cast<jboolean>(connected)); }
void setSpeaker(bool on) { javaCall("setSpeaker", "(Z)V", static_cast<jboolean>(on)); }
void setSession(oz::Session* s) { std::lock_guard<std::mutex> l(g_sessionMutex); g_session = s; }
void pickImage() { javaCall("pickImage", "()V"); }           // opens the system picker / handles a pending share; result arrives via nativeImagePicked
} // namespace platform
} // namespace om

// ---- Java -> C++ --------------------------------------------------------------------------------------------------
extern "C" {

JNIEXPORT void JNICALL Java_com_ozora_connect_OzoraConnectActivity_nativePeers(JNIEnv* env, jclass, jobjectArray ids, jobjectArray names, jintArray status) {
    std::vector<om::Peer> list;
    const jsize n = env->GetArrayLength(ids);
    jint* st = env->GetIntArrayElements(status, nullptr);
    for (jsize i = 0; i < n; ++i) {
        jstring id = static_cast<jstring>(env->GetObjectArrayElement(ids, i));
        jstring nm = static_cast<jstring>(env->GetObjectArrayElement(names, i));
        // WifiP2pDevice status: 0 connected, 1 invited, 2 failed, 3 available, 4 unavailable
        list.push_back({om::fromJava(env, id), om::fromJava(env, nm), st[i] == 4, st[i] == 1, st[i] == 0});
        env->DeleteLocalRef(id); env->DeleteLocalRef(nm);
    }
    env->ReleaseIntArrayElements(status, st, JNI_ABORT);
    std::lock_guard<std::mutex> l(om::g_mutex);
    om::g_peers = std::move(list);
}

JNIEXPORT void JNICALL Java_com_ozora_connect_OzoraConnectActivity_nativeLink(JNIEnv* env, jclass, jboolean connected, jboolean owner, jstring ip) {
    const std::string addr = om::fromJava(env, ip);
    std::lock_guard<std::mutex> l(om::g_mutex);
    om::g_state.connected = connected; om::g_state.owner = owner; om::g_state.ownerIp = addr;
    om::g_state.connecting = false;
    if (connected) om::g_state.error.clear();
}

JNIEXPORT void JNICALL Java_com_ozora_connect_OzoraConnectActivity_nativeStatus(JNIEnv* env, jclass, jboolean ready, jboolean scanning, jstring error) {
    const std::string e = om::fromJava(env, error);
    std::lock_guard<std::mutex> l(om::g_mutex);
    om::g_state.ready = ready; om::g_state.scanning = scanning; om::g_state.error = e;
    if (!e.empty()) om::g_state.connecting = false;
}

JNIEXPORT void JNICALL Java_com_ozora_connect_OzoraConnectActivity_nativeSelf(JNIEnv* env, jclass, jstring name) {
    const std::string s = om::fromJava(env, name);
    std::lock_guard<std::mutex> l(om::g_mutex);
    if (!s.empty()) om::g_self = s;
}

// Java read the chosen/shared image fully into memory (its own ContentResolver stream) and hands us the raw file
// bytes here; we just forward them into the reliable chat/image pipeline, same as the desktop file-dialog path.
JNIEXPORT void JNICALL Java_com_ozora_connect_OzoraConnectActivity_nativeImagePicked(JNIEnv* env, jclass, jbyteArray data) {
    if (!data) return;
    std::lock_guard<std::mutex> l(om::g_sessionMutex);
    if (!om::g_session) return;
    const jsize n = env->GetArrayLength(data);
    std::vector<uint8_t> bytes(static_cast<size_t>(n));
    env->GetByteArrayRegion(data, 0, n, reinterpret_cast<jbyte*>(bytes.data()));
    om::g_session->sendImage(std::move(bytes));
}

} // extern "C"

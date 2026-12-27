// platform/Platform.h - the few phone services outside the radio link.
#pragma once
#include <string>
#include "net/Session.h"

namespace om::platform {

// Ringtone, call-audio mode and the "call running" service. Safe to call from any thread.
void onCallState(oz::Call state, const std::string& peer);
void onLink(bool connected);            // keeps a foreground service up while two phones are linked
void setSpeaker(bool on);

} // namespace om::platform

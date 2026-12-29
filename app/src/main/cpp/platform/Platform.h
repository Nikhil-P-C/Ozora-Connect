// platform/Platform.h - the few phone services outside the radio link.
#pragma once
#include <string>
#include "net/Session.h"

namespace om::platform {

// Ringtone, call-audio mode and the "call running" service. Safe to call from any thread.
void onCallState(oz::Call state, const std::string& peer);
void onLink(bool connected);            // keeps a foreground service up while two phones are linked
void setSpeaker(bool on);

// A picked or shared picture arrives later from the phone's UI, so the session it should go to is remembered once
// up front. pickImage() opens the system photo picker (Android only; the desktop build uses SDL's own file dialog
// directly in ChatScreen instead, since it doesn't need a Java bridge).
void setSession(oz::Session* s);
void pickImage();

} // namespace om::platform

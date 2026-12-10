#include "LinkBridge.h"
struct LinkBridge::Impl {};
LinkBridge::LinkBridge() : impl (nullptr) {}
LinkBridge::~LinkBridge() {}
bool LinkBridge::isAvailable() { return false; }
void LinkBridge::enable (bool) {}
bool LinkBridge::isEnabled() const { return false; }
int LinkBridge::numPeers() const { return 0; }
void LinkBridge::capture (double, double&, double&) {}
void LinkBridge::setTempo (double) {}

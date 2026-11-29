// provisioning_screen.h -- what the panel shows while it's waiting to be
// paired: a scannable QR code (pointing at the setup page) alternating with
// plain text (hotspot name + IP), so a phone never needs a printed card.
#pragma once
#include <cstdint>

class Display;

namespace provisioning_screen {
// Call every loop() iteration while net::state() == ProvState::Provisioning.
// Redraws only on its own internal interval, not every call.
void tick(Display *disp, uint32_t now);
}  // namespace provisioning_screen

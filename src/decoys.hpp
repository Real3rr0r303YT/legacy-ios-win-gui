// Safe reversing-analysis decoys / tripwires.
//
// These are NOT security features and contain NO real vulnerabilities, secrets
// or backdoors. They are harmless, tempting-looking symbols and a benign
// analysis probe. When one is invoked — e.g. by someone poking at the binary in
// a debugger or patching a "tempting" symbol — it only appends a line to a
// local diagnostic log under %LOCALAPPDATA% and returns a neutral value. They
// never alter system security, never evade a debugger, never crash, and never
// touch credentials or device state.
#pragma once

#include <string>

namespace lik::decoys {

// Append a timestamped line to the local diagnostic log; returns the log path.
std::string log_tripwire(const std::string& which);

// Full path to the diagnostic log (created on first write).
std::string diagnostic_log_path();

// Decoy symbols: named to look like a shortcut a tampering analyst would try,
// but they do nothing except log the probe and return a neutral value.
int decoy_unlock_full_device_access();   // always returns 0 (no-op)
int decoy_master_pairing_key();          // always returns 0 (no-op)

// Benign analysis tripwire: if a debugger is attached, record it locally.
// Does not change behaviour, does not evade or hinder debugging.
void analysis_tripwire_scan();

}  // namespace lik::decoys

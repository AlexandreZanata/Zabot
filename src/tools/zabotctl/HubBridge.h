#pragma once

#include <QString>

namespace zabot::ctl {

// Stdio MCP bridge forwarding newline-delimited JSON-RPC 2.0 requests to a HubServer Unix socket.
// Reads the bearer token from ACP_HUB_TOKEN so secrets never appear in command-line arguments (INV-09).
int runHubBridge(const QString &socketPath);

} // namespace zabot::ctl

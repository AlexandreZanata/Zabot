#pragma once

#include <QString>

namespace zabot::ctl {

// Single-agent ACP v1 server over stdio wrapping OrchestratorEngine (ADR-0015).
// Clients (editors like Zed/JetBrains/Neovim or CLI harnesses) talk to ONE agent while
// OrchestratorEngine coordinates multiple native ACP agents in a dynamic DAG (INV-01).
int runAcpServer(const QString &configPath, bool acceptUnsandboxed);

} // namespace zabot::ctl

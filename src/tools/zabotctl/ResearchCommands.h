#pragma once

#include <QStringList>

namespace zabot::ctl {

// Handles `zabotctl research papers|start|status|archive|stop|prove ...` (ADR-0028).
int runResearchCommand(QStringList args);

} // namespace zabot::ctl

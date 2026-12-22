#pragma once

#include <QJsonObject>
#include <QString>

namespace zabot::policy {

enum class ConnectorAction { Allow, Ask, Deny };

struct ConnectorDecision {
    ConnectorAction action = ConnectorAction::Deny;
    bool always = false;   // ask_always: never satisfied by the bot's approvals mode or by a past answer
    bool write = true;     // the tool may change something in the app
    bool known = false;    // a rule of the manifest matched the tool
    QString title;         // owner-facing title from the manifest (or the tool name)
    QString reason;        // why it was denied, addressed to the agent
};

// Decides whether an agent may call a connector tool (ADR-0021, INV-08). Pure function of the connector manifest
// (`tools[]`: match, mode, write, title), the access the owner gave the connector, and the bot's approvals mode.
//
// Fails closed:
//   - a `deny` rule wins wherever it is in the list, and `ask_always` wins over `allow` and `ask`; both ignore case;
//   - among `allow` and `ask`, the first match wins (manifest order, case-sensitive);
//   - a tool that no rule covers, or a rule with an unknown mode, always asks;
//   - with read-only access, a tool that writes is denied.
class ConnectorGate
{
public:
    // access: "read" | "write". approvalsMode: "ask" | "deny" | "auto" | "allow" (bots/<id>.json).
    static ConnectorDecision evaluate(const QJsonObject &manifest, const QString &access,
                                      const QString &approvalsMode, const QString &tool);

    // Full text of the arguments for the approval card, one per line and never cut. Invisible characters that could
    // make the card differ from what is sent (bidirectional overrides, control characters) are spelled out.
    static QString describeArguments(const QJsonObject &arguments);
    static QString visibleText(const QString &text);
};

} // namespace zabot::policy

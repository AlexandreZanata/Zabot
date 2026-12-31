#pragma once

#include <QString>
#include <QStringList>

namespace zabot::accounts {

// How an agent keeps two logins apart (ADR-0026).
enum class Separation {
    Env,    // a variable points to the account's folder
    Home,   // private home folder and private keyring inside the sandbox
    Single  // not separable: only the computer's login
};

// Id of the computer's own login. It never becomes a folder nor a variable.
QString systemAccount();
bool isSystemAccount(const QString &account);

Separation separationFor(const QString &agent);
QString separationName(Separation s);
// Variable that points to the account's folder, or empty when the agent does not use one.
QString envVariable(const QString &agent);

// The account a launch must use: the explicit choice, else the default, else the computer's login. An empty result
// means the computer's login. The accounts that merely exist are not an input: Zabot never picks one by itself.
QString resolve(const QString &chosen, const QString &defaultAccount);

struct Environment {
    QString name;   // empty = no variable at all
    QString value;
};
Environment environmentFor(const QString &agent, const QString &accountsRoot, const QString &account);

// Agents that dev mode offers for a team or a space.
QStringList knownAgents();

} // namespace zabot::accounts

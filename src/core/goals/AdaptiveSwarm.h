#pragma once

#include "GoalSpec.h"
#include <QJsonArray>

namespace zabot::goals::swarm {

bool configure(GoalSpec &spec);
int chooseSize(const QJsonArray &memory, int maximum);
bool selected(const GoalSpec &spec, int size, int node);
bool approved(const QString &reply);
QStringList used(const QString &reply);
QString guidance(const GoalSpec &spec, int node, const QJsonArray &memory);

} // namespace zabot::goals::swarm

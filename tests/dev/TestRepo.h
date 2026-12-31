#pragma once

#include "../../src/core/util/Command.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest/QtTest>

// A throwaway repository with a bare "remote" next to it.
struct TestRepo {
    QTemporaryDir dir;
    QString path = dir.filePath(QStringLiteral("shop"));
    QString remote = dir.filePath(QStringLiteral("remote.git"));

    TestRepo()
    {
        QDir().mkpath(path);
        git({ "init", "-q", "-b", "main" });
        git({ "config", "user.name", "Owner" });
        git({ "config", "user.email", "owner@example.invalid" });
        write("a.txt", "one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\n");
        write("b.txt", "b\n");
        write(".gitignore", "node_modules/\n.env\n");
        git({ "add", "-A" });
        git({ "commit", "-q", "-m", "first" });
        zabot::util::runCommand("git", { "init", "-q", "--bare", "-b", "main", remote }, dir.path());
        git({ "remote", "add", "origin", remote });
        git({ "push", "-q", "origin", "main" });
    }
    QString git(const QStringList &args, const QString &cwd = QString()) const
    {
        const auto r = zabot::util::runCommand("git", args, cwd.isEmpty() ? path : cwd);
        if (!r.ok())
            qWarning("git %s: %s", qPrintable(args.join(' ')), qPrintable(r.failure()));
        return r.text();
    }
    void write(const QString &file, const QByteArray &text, const QString &base = QString()) const
    {
        const QString full = (base.isEmpty() ? path : base) + '/' + file;
        QDir().mkpath(QFileInfo(full).absolutePath());
        QFile f(full);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(text);
    }
    QByteArray read(const QString &file, const QString &base = QString()) const
    {
        QFile f((base.isEmpty() ? path : base) + '/' + file);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
};

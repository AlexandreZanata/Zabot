#include "HubBridge.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QTextStream>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace zabot::ctl {

namespace {

bool writeAll(int fd, const QByteArray &data)
{
    qsizetype sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::write(fd, data.constData() + sent, size_t(data.size() - sent));
        if (n > 0)
            sent += n;
        else if (n < 0 && errno == EINTR)
            continue;
        else
            return false;
    }
    return true;
}

} // namespace

int runHubBridge(const QString &socketPath)
{
    QTextStream err(stderr);
    const QString token = qEnvironmentVariable("ACP_HUB_TOKEN");
    if (socketPath.isEmpty()) {
        err << "Uso: zabotctl hub-bridge --socket <caminho>\n";
        err.flush();
        return 1;
    }
    if (token.isEmpty()) {
        err << "ACP_HUB_TOKEN não definido.\n";
        err.flush();
        return 2;
    }

    const int sfd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (sfd < 0) {
        err << "Não foi possível criar socket Unix.\n";
        err.flush();
        return 2;
    }
    struct sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    const QByteArray pathBytes = socketPath.toUtf8();
    if (pathBytes.size() >= int(sizeof(addr.sun_path))) {
        ::close(sfd);
        err << "Caminho do socket muito longo.\n";
        err.flush();
        return 2;
    }
    std::strncpy(addr.sun_path, pathBytes.constData(), sizeof(addr.sun_path) - 1);
    if (::connect(sfd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0) {
        err << "Falha ao conectar em " << socketPath << ": " << QString::fromLocal8Bit(std::strerror(errno)) << "\n";
        err.flush();
        ::close(sfd);
        return 2;
    }

    QByteArray inBuf;
    QByteArray sockBuf;
    QSocketNotifier stdinNot(STDIN_FILENO, QSocketNotifier::Read);
    QSocketNotifier sockNot(sfd, QSocketNotifier::Read);

    QObject::connect(&stdinNot, &QSocketNotifier::activated, [&]() {
        char buf[8192];
        const ssize_t n = ::read(STDIN_FILENO, buf, sizeof(buf));
        if (n <= 0) {
            QCoreApplication::exit(0);
            return;
        }
        inBuf.append(buf, int(n));
        int nl = -1;
        while ((nl = inBuf.indexOf('\n')) >= 0) {
            const QByteArray line = inBuf.left(nl).trimmed();
            inBuf.remove(0, nl + 1);
            if (line.isEmpty())
                continue;
            QJsonParseError pe{};
            const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject())
                continue;
            QJsonObject req = doc.object();
            req.insert("_token", token);
            const QByteArray out = QJsonDocument(req).toJson(QJsonDocument::Compact) + '\n';
            if (!writeAll(sfd, out)) {
                QCoreApplication::exit(2);
                return;
            }
        }
    });

    QObject::connect(&sockNot, &QSocketNotifier::activated, [&]() {
        char buf[8192];
        const ssize_t n = ::read(sfd, buf, sizeof(buf));
        if (n <= 0) {
            QCoreApplication::exit(0);
            return;
        }
        sockBuf.append(buf, int(n));
        int nl = -1;
        while ((nl = sockBuf.indexOf('\n')) >= 0) {
            const QByteArray line = sockBuf.left(nl + 1);
            sockBuf.remove(0, nl + 1);
            writeAll(STDOUT_FILENO, line);
        }
    });

    const int rc = QCoreApplication::exec();
    ::close(sfd);
    return rc;
}

} // namespace zabot::ctl

#pragma once

#include <QByteArray>
#include <QString>

namespace zabot::router {

// Ed25519 cryptographic signing & verification for model catalogs (ADR-0020).
// Uses OpenSSL 3.0 libcrypto when ZABOT_HAVE_LIBCRYPTO is defined.
class CatalogSignature
{
public:
    static bool available();
    static QString defaultSigPath(const QString &catalogPath);

    static bool generateKeypair(const QString &privPemPath, const QString &pubPemPath, QString *error = nullptr);
    static bool signBytes(const QByteArray &data, const QString &privPemPath, QByteArray *sigOut, QString *error = nullptr);
    static bool verifyBytes(const QByteArray &data, const QByteArray &sig, const QString &pubPemPath, QString *error = nullptr);

    static bool signFile(const QString &catalogPath, const QString &privPemPath,
                         const QString &sigPath = QString(), QString *error = nullptr);
    static bool verifyFile(const QString &catalogPath, const QString &pubPemPath,
                           const QString &sigPath = QString(), QString *error = nullptr);
};

} // namespace zabot::router

#include "CatalogSignature.h"

#include "../i18n/Translator.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#ifdef ZABOT_HAVE_LIBCRYPTO
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/err.h>
#endif

namespace zabot::router {

namespace {

#ifdef ZABOT_HAVE_LIBCRYPTO
QString opensslErr()
{
    const unsigned long e = ERR_get_error();
    if (e == 0)
        return QStringLiteral("OpenSSL error");
    char buf[256] = {};
    ERR_error_string_n(e, buf, sizeof(buf));
    return QString::fromLatin1(buf);
}
#endif

} // namespace

bool CatalogSignature::available()
{
#ifdef ZABOT_HAVE_LIBCRYPTO
    return true;
#else
    return false;
#endif
}

QString CatalogSignature::defaultSigPath(const QString &catalogPath)
{
    return catalogPath + QStringLiteral(".sig");
}

bool CatalogSignature::generateKeypair(const QString &privPemPath, const QString &pubPemPath, QString *error)
{
#ifndef ZABOT_HAVE_LIBCRYPTO
    Q_UNUSED(privPemPath);
    Q_UNUSED(pubPemPath);
    if (error) *error = i18n::tr("catalog.crypto_unavail");
    return false;
#else
    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr);
    if (!pctx) {
        if (error) *error = opensslErr();
        return false;
    }
    EVP_PKEY *pkey = nullptr;
    if (EVP_PKEY_keygen_init(pctx) <= 0 || EVP_PKEY_keygen(pctx, &pkey) <= 0) {
        if (error) *error = opensslErr();
        EVP_PKEY_CTX_free(pctx);
        return false;
    }
    EVP_PKEY_CTX_free(pctx);

    QDir().mkpath(QFileInfo(privPemPath).absolutePath());
    QDir().mkpath(QFileInfo(pubPemPath).absolutePath());

    BIO *privBio = BIO_new(BIO_s_mem());
    BIO *pubBio = BIO_new(BIO_s_mem());
    bool ok = (PEM_write_bio_PrivateKey(privBio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1)
              && (PEM_write_bio_PUBKEY(pubBio, pkey) == 1);
    if (!ok) {
        if (error) *error = opensslErr();
    } else {
        char *pData = nullptr;
        const long pLen = BIO_get_mem_data(privBio, &pData);
        QSaveFile fPriv(privPemPath);
        if (!fPriv.open(QIODevice::WriteOnly)) {
            if (error) *error = fPriv.errorString();
            ok = false;
        } else {
            fPriv.write(pData, pLen);
            fPriv.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            ok = fPriv.commit();
            if (!ok && error) *error = fPriv.errorString();
        }
        if (ok) {
            char *pubData = nullptr;
            const long pubLen = BIO_get_mem_data(pubBio, &pubData);
            QSaveFile fPub(pubPemPath);
            if (!fPub.open(QIODevice::WriteOnly)) {
                if (error) *error = fPub.errorString();
                ok = false;
            } else {
                fPub.write(pubData, pubLen);
                ok = fPub.commit();
                if (!ok && error) *error = fPub.errorString();
            }
        }
    }
    BIO_free(privBio);
    BIO_free(pubBio);
    EVP_PKEY_free(pkey);
    return ok;
#endif
}

bool CatalogSignature::signBytes(const QByteArray &data, const QString &privPemPath,
                                 QByteArray *sigOut, QString *error)
{
#ifndef ZABOT_HAVE_LIBCRYPTO
    Q_UNUSED(data);
    Q_UNUSED(privPemPath);
    Q_UNUSED(sigOut);
    if (error) *error = i18n::tr("catalog.crypto_unavail");
    return false;
#else
    QFile f(privPemPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    const QByteArray pem = f.readAll();
    BIO *bio = BIO_new_mem_buf(pem.constData(), int(pem.size()));
    EVP_PKEY *pkey = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    if (!pkey) {
        if (error) *error = opensslErr();
        return false;
    }

    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    size_t sigLen = 0;
    bool ok = (EVP_DigestSignInit(ctx, nullptr, nullptr, nullptr, pkey) == 1)
              && (EVP_DigestSign(ctx, nullptr, &sigLen,
                                 reinterpret_cast<const unsigned char *>(data.constData()),
                                 size_t(data.size())) == 1);
    QByteArray sig;
    if (ok) {
        sig.resize(int(sigLen));
        ok = (EVP_DigestSign(ctx,
                             reinterpret_cast<unsigned char *>(sig.data()), &sigLen,
                             reinterpret_cast<const unsigned char *>(data.constData()),
                             size_t(data.size())) == 1);
        if (ok)
            sig.resize(int(sigLen));
    }
    if (!ok && error)
        *error = opensslErr();
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(pkey);
    if (ok && sigOut)
        *sigOut = sig.toBase64() + '\n';
    return ok;
#endif
}

bool CatalogSignature::verifyBytes(const QByteArray &data, const QByteArray &sig,
                                   const QString &pubPemPath, QString *error)
{
#ifndef ZABOT_HAVE_LIBCRYPTO
    Q_UNUSED(data);
    Q_UNUSED(sig);
    Q_UNUSED(pubPemPath);
    if (error) *error = i18n::tr("catalog.crypto_unavail");
    return false;
#else
    QFile f(pubPemPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    const QByteArray pem = f.readAll();
    BIO *bio = BIO_new_mem_buf(pem.constData(), int(pem.size()));
    EVP_PKEY *pkey = PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    if (!pkey) {
        if (error) *error = opensslErr();
        return false;
    }

    const QByteArray rawSig = QByteArray::fromBase64(sig.trimmed());
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    const bool ok = (EVP_DigestVerifyInit(ctx, nullptr, nullptr, nullptr, pkey) == 1)
                    && (EVP_DigestVerify(ctx,
                                         reinterpret_cast<const unsigned char *>(rawSig.constData()),
                                         size_t(rawSig.size()),
                                         reinterpret_cast<const unsigned char *>(data.constData()),
                                         size_t(data.size())) == 1);
    if (!ok && error)
        *error = i18n::tr("catalog.verify_fail", { opensslErr() });
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(pkey);
    return ok;
#endif
}

bool CatalogSignature::signFile(const QString &catalogPath, const QString &privPemPath,
                                const QString &sigPath, QString *error)
{
    QFile f(catalogPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QByteArray sig;
    if (!signBytes(f.readAll(), privPemPath, &sig, error))
        return false;
    const QString outPath = sigPath.isEmpty() ? defaultSigPath(catalogPath) : sigPath;
    QSaveFile sf(outPath);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (error) *error = sf.errorString();
        return false;
    }
    sf.write(sig);
    if (!sf.commit()) {
        if (error) *error = sf.errorString();
        return false;
    }
    return true;
}

bool CatalogSignature::verifyFile(const QString &catalogPath, const QString &pubPemPath,
                                  const QString &sigPath, QString *error)
{
    QFile f(catalogPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    const QString sp = sigPath.isEmpty() ? defaultSigPath(catalogPath) : sigPath;
    QFile sf(sp);
    if (!sf.open(QIODevice::ReadOnly)) {
        if (error) *error = i18n::tr("catalog.verify_fail", { sf.errorString() });
        return false;
    }
    return verifyBytes(f.readAll(), sf.readAll(), pubPemPath, error);
}

} // namespace zabot::router

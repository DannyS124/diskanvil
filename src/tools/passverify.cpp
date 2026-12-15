// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#include "passverify.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/params.h>

// The Argon2 KDF parameter names arrived with OpenSSL 3.2; older headers (e.g. OpenSSL 3.0 on
// Ubuntu 22.04, where the AppImage is built) don't define them. Fall back to OpenSSL's own string
// values so this compiles everywhere - where the provider has no Argon2, EVP_KDF_fetch just returns
// null and argon2() below degrades to "no match", which is the right behaviour on an old library.
#ifndef OSSL_KDF_PARAM_ARGON2_MEMCOST
#define OSSL_KDF_PARAM_ARGON2_MEMCOST "memcost"
#endif
#ifndef OSSL_KDF_PARAM_ARGON2_LANES
#define OSSL_KDF_PARAM_ARGON2_LANES "lanes"
#endif
#ifndef OSSL_KDF_PARAM_THREADS
#define OSSL_KDF_PARAM_THREADS "threads"
#endif

#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

// Verifying a LUKS passphrase without cryptsetup. The steps match LUKS's own on-disk format:
//   1. derive a key from the passphrase with the key slot's KDF (Argon2 or PBKDF2),
//   2. decrypt the key slot's anti-forensically split key material (AES-XTS) with it,
//   3. merge the stripes back into a candidate master key,
//   4. hash that candidate (PBKDF2) and compare to the digest the header stores.
// A match means the passphrase fits that key slot. All primitives come from OpenSSL.

namespace passverify {
namespace {

// Reads a drive, header file or raw device.
//
// Windows is the awkward case. QFile can't reliably open a raw device path (it normalises the
// "\\?\" / "\\.\" prefixes and the open fails), so there we open the handle with CreateFileW
// directly. A raw volume/disk handle also only accepts reads that are sector-aligned and a whole
// number of sectors, so each request is widened to 4 KiB boundaries (a multiple of both 512- and
// 4096-byte sectors) and the wanted bytes are sliced out. On Linux the kernel allows any offset and
// length through an ordinary QFile.
//
// A path may carry a base offset as "<path>|<decimal>". This is how the proven BitLocker route works
// on Windows: a locked volume has no drive letter, so DiskAnvil opens the whole physical drive
// (\\.\PhysicalDriveN) and sets the base to the partition's byte offset, so every read lands inside
// that partition. Offsets the engine passes are relative to the partition start, as on Linux.
quint64 splitBase(QString &path)
{
    const int bar = path.lastIndexOf(QLatin1Char('|'));
    if (bar < 0)
        return 0;
    bool ok = false;
    const quint64 base = path.mid(bar + 1).toULongLong(&ok);
    if (!ok)
        return 0;
    path = path.left(bar);
    return base;
}

#ifdef Q_OS_WIN
class DevReader
{
public:
    ~DevReader()
    {
        if (m_h != INVALID_HANDLE_VALUE)
            CloseHandle(m_h);
    }

    bool open(const QString &pathWithBase)
    {
        QString path = pathWithBase;
        m_base = splitBase(path);
        // Share read+write so a volume Windows still has open can be read. No FILE_FLAG_NO_BUFFERING:
        // a volume handle already needs sector-aligned offsets and lengths (which readAt gives), and
        // that flag would additionally demand a sector-aligned buffer, which QByteArray is not.
        m_h = CreateFileW(reinterpret_cast<const wchar_t *>(path.utf16()), GENERIC_READ,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        return m_h != INVALID_HANDLE_VALUE;
    }

    QByteArray readAt(quint64 offset, qsizetype len)
    {
        if (m_h == INVALID_HANDLE_VALUE || len <= 0)
            return {};
        offset += m_base;
        constexpr quint64 kAlign = 4096;
        const quint64 start = (offset / kAlign) * kAlign;
        const quint64 end = ((offset + quint64(len) + kAlign - 1) / kAlign) * kAlign;
        LARGE_INTEGER pos;
        pos.QuadPart = qint64(start);
        if (!SetFilePointerEx(m_h, pos, nullptr, FILE_BEGIN))
            return {};
        QByteArray block(qsizetype(end - start), Qt::Uninitialized);
        DWORD got = 0;
        if (!ReadFile(m_h, block.data(), DWORD(block.size()), &got, nullptr))
            return {};
        block.truncate(qsizetype(got));
        const qsizetype rel = qsizetype(offset - start);
        if (rel >= block.size())
            return {};
        return block.mid(rel, len);
    }

private:
    HANDLE m_h = INVALID_HANDLE_VALUE;
    quint64 m_base = 0;
};
#else
class DevReader
{
public:
    bool open(const QString &pathWithBase)
    {
        QString path = pathWithBase;
        m_base = splitBase(path);
        m_file.setFileName(path);
        return m_file.open(QIODevice::ReadOnly);
    }

    QByteArray readAt(quint64 offset, qsizetype len)
    {
        if (len <= 0 || !m_file.seek(qint64(m_base + offset)))
            return {};
        return m_file.read(len);
    }

private:
    QFile m_file;
    quint64 m_base = 0;
};
#endif

// OpenSSL digest name for a LUKS hash spec ("sha256" -> "SHA256"). Empty if we don't offer it.
QByteArray osslHash(const QString &spec)
{
    const QString s = spec.toLower();
    if (s == QLatin1String("sha1")) return "SHA1";
    if (s == QLatin1String("sha256")) return "SHA256";
    if (s == QLatin1String("sha512")) return "SHA512";
    if (s == QLatin1String("ripemd160")) return "RIPEMD160";
    return {};
}

int hashLen(const QByteArray &osslName)
{
    const EVP_MD *md = EVP_get_digestbyname(osslName.constData());
    return md ? EVP_MD_get_size(md) : 0;
}

// One hash of (4-byte big-endian counter || data), used by the anti-forensic diffuser.
bool digestWithCounter(const QByteArray &osslName, quint32 counter, const unsigned char *data,
                       size_t len, unsigned char *out)
{
    const EVP_MD *md = EVP_get_digestbyname(osslName.constData());
    if (!md)
        return false;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx)
        return false;
    unsigned char be[4];
    qToBigEndian(counter, be);
    bool ok = EVP_DigestInit_ex(ctx, md, nullptr) == 1 && EVP_DigestUpdate(ctx, be, 4) == 1
              && EVP_DigestUpdate(ctx, data, len) == 1 && EVP_DigestFinal_ex(ctx, out, nullptr) == 1;
    EVP_MD_CTX_free(ctx);
    return ok;
}

// LUKS/TKS1 anti-forensic diffuser: rehash the buffer in digest-sized blocks, each salted with its
// index, in place. (cryptsetup's diffuse().)
bool diffuse(QByteArray &buf, const QByteArray &osslName)
{
    const int dl = hashLen(osslName);
    if (dl <= 0)
        return false;
    auto *p = reinterpret_cast<unsigned char *>(buf.data());
    const qsizetype full = buf.size() / dl;
    const qsizetype rest = buf.size() % dl;
    for (qsizetype i = 0; i < full; ++i)
        if (!digestWithCounter(osslName, quint32(i), p + i * dl, size_t(dl), p + i * dl))
            return false;
    if (rest) {
        unsigned char tmp[EVP_MAX_MD_SIZE];
        if (!digestWithCounter(osslName, quint32(full), p + full * dl, size_t(rest), tmp))
            return false;
        memcpy(p + full * dl, tmp, size_t(rest));
    }
    return true;
}

// Merge `stripes` anti-forensic stripes of `blockSize` bytes back into the master key.
QByteArray afMerge(const QByteArray &src, int blockSize, int stripes, const QByteArray &osslName)
{
    QByteArray block(blockSize, '\0');
    for (int i = 0; i < stripes - 1; ++i) {
        auto *b = reinterpret_cast<unsigned char *>(block.data());
        const auto *s = reinterpret_cast<const unsigned char *>(src.constData()) + qsizetype(i) * blockSize;
        for (int j = 0; j < blockSize; ++j)
            b[j] ^= s[j];
        if (!diffuse(block, osslName))
            return {};
    }
    auto *b = reinterpret_cast<unsigned char *>(block.data());
    const auto *s = reinterpret_cast<const unsigned char *>(src.constData()) + qsizetype(stripes - 1) * blockSize;
    for (int j = 0; j < blockSize; ++j)
        b[j] ^= s[j];
    return block;
}

// PBKDF2, via OpenSSL, to `outLen` bytes. Empty on failure.
QByteArray pbkdf2(const QByteArray &pass, const QByteArray &salt, quint64 iter,
                  const QByteArray &osslHashName, int outLen)
{
    EVP_KDF *kdf = EVP_KDF_fetch(nullptr, "PBKDF2", nullptr);
    if (!kdf)
        return {};
    EVP_KDF_CTX *ctx = EVP_KDF_CTX_new(kdf);
    EVP_KDF_free(kdf);
    if (!ctx)
        return {};
    unsigned int iterations = static_cast<unsigned int>(iter);
    int pkcs5 = 1; // allow the salt/iteration values LUKS uses without PKCS5 lower bounds
    OSSL_PARAM params[] = {
        OSSL_PARAM_octet_string(OSSL_KDF_PARAM_PASSWORD, const_cast<char *>(pass.constData()), size_t(pass.size())),
        OSSL_PARAM_octet_string(OSSL_KDF_PARAM_SALT, const_cast<char *>(salt.constData()), size_t(salt.size())),
        OSSL_PARAM_uint(OSSL_KDF_PARAM_ITER, &iterations),
        OSSL_PARAM_utf8_string(OSSL_KDF_PARAM_DIGEST, const_cast<char *>(osslHashName.constData()), size_t(osslHashName.size())),
        OSSL_PARAM_int(OSSL_KDF_PARAM_PKCS5, &pkcs5),
        OSSL_PARAM_END};
    QByteArray out(outLen, '\0');
    const int rc = EVP_KDF_derive(ctx, reinterpret_cast<unsigned char *>(out.data()), size_t(outLen), params);
    EVP_KDF_CTX_free(ctx);
    return rc == 1 ? out : QByteArray();
}

// Argon2 (id/i/d), via OpenSSL, to `outLen` bytes. memoryKiB is the LUKS "memory" field.
QByteArray argon2(const QByteArray &variant, const QByteArray &pass, const QByteArray &salt,
                  quint32 timeCost, quint32 memoryKiB, quint32 lanes, int outLen)
{
    EVP_KDF *kdf = EVP_KDF_fetch(nullptr, variant.constData(), nullptr);
    if (!kdf)
        return {};
    EVP_KDF_CTX *ctx = EVP_KDF_CTX_new(kdf);
    EVP_KDF_free(kdf);
    if (!ctx)
        return {};
    // lanes is Argon2's parallelism (it changes the result); threads only parallelises the work.
    // OpenSSL rejects threads > 1 unless its provider was built with thread support, so keep it at 1
    // and derive single-threaded - the output is identical, which is all a verifier needs.
    unsigned int t = timeCost, m = memoryKiB, p = lanes, threads = 1;
    OSSL_PARAM params[] = {
        OSSL_PARAM_octet_string(OSSL_KDF_PARAM_PASSWORD, const_cast<char *>(pass.constData()), size_t(pass.size())),
        OSSL_PARAM_octet_string(OSSL_KDF_PARAM_SALT, const_cast<char *>(salt.constData()), size_t(salt.size())),
        OSSL_PARAM_uint(OSSL_KDF_PARAM_ITER, &t),
        OSSL_PARAM_uint(OSSL_KDF_PARAM_ARGON2_MEMCOST, &m),
        OSSL_PARAM_uint(OSSL_KDF_PARAM_ARGON2_LANES, &p),
        OSSL_PARAM_uint(OSSL_KDF_PARAM_THREADS, &threads),
        OSSL_PARAM_END};
    QByteArray out(outLen, '\0');
    const int rc = EVP_KDF_derive(ctx, reinterpret_cast<unsigned char *>(out.data()), size_t(outLen), params);
    EVP_KDF_CTX_free(ctx);
    return rc == 1 ? out : QByteArray();
}

// Decrypt a LUKS2 key-slot area encrypted with aes-xts-plain64, one 512-byte sector at a time with
// the tweak set to the sector index (plain64 = 64-bit little-endian sector number). `wantBytes` is
// how much of the decrypted area we need (the anti-forensic material); the rest is ignored.
QByteArray decryptXtsPlain64(const QByteArray &area, const QByteArray &key, qsizetype wantBytes)
{
    const char *cipher = key.size() == 64 ? "AES-256-XTS" : key.size() == 32 ? "AES-128-XTS" : nullptr;
    if (!cipher)
        return {};
    EVP_CIPHER *c = EVP_CIPHER_fetch(nullptr, cipher, nullptr);
    if (!c)
        return {};
    constexpr int kSector = 512;
    QByteArray out(wantBytes, '\0');
    bool ok = true;
    for (qsizetype off = 0; off < wantBytes && ok; off += kSector) {
        const quint64 sector = quint64(off / kSector);
        unsigned char tweak[16] = {0};
        qToLittleEndian(sector, tweak); // low 8 bytes = sector number, high 8 = 0
        const qsizetype thisLen = qMin<qsizetype>(kSector, area.size() - off);
        if (thisLen <= 0) { ok = false; break; }
        EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
        if (!ctx) { ok = false; break; }
        int outl = 0;
        ok = EVP_DecryptInit_ex2(ctx, c, reinterpret_cast<const unsigned char *>(key.constData()), tweak, nullptr) == 1
             && EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char *>(out.data()) + off, &outl,
                                  reinterpret_cast<const unsigned char *>(area.constData()) + off, int(thisLen)) == 1;
        EVP_CIPHER_CTX_free(ctx);
    }
    EVP_CIPHER_free(c);
    return ok ? out : QByteArray();
}

// ---- LUKS2 -------------------------------------------------------------------------------------

Result luks2(DevReader &f, const QByteArray &passphrase)
{
    Result r;
    // Binary header: magic(6) version(2) hdr_size(8, big-endian) at offset 8.
    const QByteArray bin = f.readAt(0, 4096);
    if (bin.size() < 4096) { r.error = QStringLiteral("could not read the LUKS2 header"); return r; }
    const quint64 hdrSize = qFromBigEndian<quint64>(reinterpret_cast<const uchar *>(bin.constData()) + 8);
    if (hdrSize <= 4096 || hdrSize > 64u * 1024 * 1024) { r.error = QStringLiteral("bad LUKS2 header size"); return r; }
    QByteArray jsonBytes = f.readAt(4096, qsizetype(hdrSize - 4096));
    const int nul = jsonBytes.indexOf('\0');
    if (nul >= 0)
        jsonBytes.truncate(nul);
    const QJsonObject root = QJsonDocument::fromJson(jsonBytes).object();
    const QJsonObject keyslots = root.value(QLatin1String("keyslots")).toObject();
    const QJsonObject digests = root.value(QLatin1String("digests")).toObject();
    if (keyslots.isEmpty() || digests.isEmpty()) { r.error = QStringLiteral("LUKS2 metadata has no key slots"); return r; }

    for (auto it = keyslots.begin(); it != keyslots.end(); ++it) {
        const QString slotId = it.key();
        const QJsonObject slot = it.value().toObject();
        if (slot.value(QLatin1String("type")).toString() != QLatin1String("luks2"))
            continue; // e.g. a reencryption slot: skip, don't fail
        const int keySize = slot.value(QLatin1String("key_size")).toInt();
        const QJsonObject af = slot.value(QLatin1String("af")).toObject();
        const QJsonObject area = slot.value(QLatin1String("area")).toObject();
        const QJsonObject kdf = slot.value(QLatin1String("kdf")).toObject();
        const int stripes = af.value(QLatin1String("stripes")).toInt(4000);
        const QByteArray afHash = osslHash(af.value(QLatin1String("hash")).toString());
        const QString areaEnc = area.value(QLatin1String("encryption")).toString();
        const int areaKeySize = area.value(QLatin1String("key_size")).toInt();
        const quint64 areaOffset = area.value(QLatin1String("offset")).toString().toULongLong();
        const quint64 areaSize = area.value(QLatin1String("size")).toString().toULongLong();
        if (afHash.isEmpty() || areaEnc != QLatin1String("aes-xts-plain64")
            || (areaKeySize != 32 && areaKeySize != 64) || keySize <= 0) {
            r.error = QStringLiteral("key slot uses a layout DiskAnvil can't test yet (%1)").arg(areaEnc);
            continue;
        }

        // 1. derive the area key from the passphrase.
        const QByteArray salt = QByteArray::fromBase64(kdf.value(QLatin1String("salt")).toString().toLatin1());
        const QString kdfType = kdf.value(QLatin1String("type")).toString();
        QByteArray areaKey;
        if (kdfType.startsWith(QLatin1String("argon2"))) {
            const QByteArray variant = kdfType.toUpper().toLatin1(); // ARGON2ID / ARGON2I / ARGON2D
            areaKey = argon2(variant, passphrase, salt,
                             quint32(kdf.value(QLatin1String("time")).toInt()),
                             quint32(kdf.value(QLatin1String("memory")).toInt()),
                             quint32(qMax(1, kdf.value(QLatin1String("cpus")).toInt(1))), areaKeySize);
        } else if (kdfType == QLatin1String("pbkdf2")) {
            const QByteArray h = osslHash(kdf.value(QLatin1String("hash")).toString());
            areaKey = pbkdf2(passphrase, salt, quint64(kdf.value(QLatin1String("iterations")).toInt()), h, areaKeySize);
        } else {
            r.error = QStringLiteral("key slot uses an unknown KDF (%1)").arg(kdfType);
            continue;
        }
        if (areaKey.isEmpty()) { r.error = QStringLiteral("key derivation failed"); continue; }

        // 2. read and decrypt the anti-forensic material.
        const qsizetype afLen = qsizetype(keySize) * stripes;
        if (areaSize < quint64(afLen)) { r.error = QStringLiteral("key slot area too small"); continue; }
        const QByteArray enc = f.readAt(areaOffset, qsizetype(areaSize));
        if (enc.size() < afLen) { r.error = QStringLiteral("could not read the key slot area"); continue; }
        const QByteArray split = decryptXtsPlain64(enc, areaKey, ((afLen + 511) / 512) * 512);
        if (split.size() < afLen) { r.error = QStringLiteral("key slot decryption failed"); continue; }

        // 3. merge the stripes into a candidate master key.
        const QByteArray master = afMerge(split.left(afLen), keySize, stripes, afHash);
        if (master.size() != keySize) { r.error = QStringLiteral("key material merge failed"); continue; }
        r.usable = true;

        // 4. check the candidate against every digest that covers this key slot.
        for (auto d = digests.begin(); d != digests.end(); ++d) {
            const QJsonObject dig = d.value().toObject();
            const QJsonArray covers = dig.value(QLatin1String("keyslots")).toArray();
            bool coversSlot = false;
            for (const auto &c : covers)
                if (c.toString() == slotId) { coversSlot = true; break; }
            if (!coversSlot || dig.value(QLatin1String("type")).toString() != QLatin1String("pbkdf2"))
                continue;
            const QByteArray dSalt = QByteArray::fromBase64(dig.value(QLatin1String("salt")).toString().toLatin1());
            const QByteArray want = QByteArray::fromBase64(dig.value(QLatin1String("digest")).toString().toLatin1());
            const QByteArray h = osslHash(dig.value(QLatin1String("hash")).toString());
            if (h.isEmpty() || want.isEmpty())
                continue;
            const QByteArray got = pbkdf2(master, dSalt, quint64(dig.value(QLatin1String("iterations")).toInt()),
                                          h, want.size());
            if (!got.isEmpty() && CRYPTO_memcmp(got.constData(), want.constData(), size_t(want.size())) == 0) {
                r.matched = true;
                r.error.clear();
                return r;
            }
        }
    }
    return r;
}

// ---- LUKS1 -------------------------------------------------------------------------------------

Result luks1(DevReader &f, const QByteArray &passphrase)
{
    Result r;
    const QByteArray h = f.readAt(0, 592); // phdr up to the key slots is 208; slots end by 592
    if (h.size() < 208) { r.error = QStringLiteral("could not read the LUKS1 header"); return r; }
    const auto *p = reinterpret_cast<const uchar *>(h.constData());
    const QString cipherName = QString::fromLatin1(h.mid(8, 32)).remove(QChar('\0'));
    const QString cipherMode = QString::fromLatin1(h.mid(40, 32)).remove(QChar('\0'));
    const QByteArray hashName = osslHash(QString::fromLatin1(h.mid(72, 32)).remove(QChar('\0')));
    const quint32 keyBytes = qFromBigEndian<quint32>(p + 108);
    const QByteArray mkDigest = h.mid(112, 20);
    const QByteArray mkSalt = h.mid(132, 32);
    const quint32 mkIter = qFromBigEndian<quint32>(p + 164);
    if (hashName.isEmpty() || keyBytes == 0 || keyBytes > 1024) { r.error = QStringLiteral("unsupported LUKS1 header"); return r; }
    if (cipherName != QLatin1String("aes") || cipherMode != QLatin1String("xts-plain64")) {
        // cbc-essiv and others need their own IV scheme; not offered yet.
        r.error = QStringLiteral("LUKS1 cipher %1-%2 isn't supported yet").arg(cipherName, cipherMode);
        return r;
    }
    constexpr int kSlots = 8;
    for (int s = 0; s < kSlots; ++s) {
        const int base = 208 + s * 48;
        if (h.size() < base + 48)
            break;
        const quint32 active = qFromBigEndian<quint32>(p + base);
        if (active != 0x00AC71F3u)
            continue; // not an active slot
        const quint32 iter = qFromBigEndian<quint32>(p + base + 4);
        const QByteArray salt = h.mid(base + 8, 32);
        const quint32 kmOffset = qFromBigEndian<quint32>(p + base + 40); // sectors
        const quint32 stripes = qFromBigEndian<quint32>(p + base + 44);
        if (stripes == 0 || stripes > 10000)
            continue;
        const QByteArray pwKey = pbkdf2(passphrase, salt, iter, hashName, int(keyBytes));
        if (pwKey.isEmpty()) { r.error = QStringLiteral("key derivation failed"); continue; }
        const qsizetype afLen = qsizetype(keyBytes) * stripes;
        const QByteArray enc = f.readAt(quint64(kmOffset) * 512, qsizetype(((afLen + 511) / 512) * 512));
        if (enc.size() < afLen) { r.error = QStringLiteral("could not read key material"); continue; }
        const QByteArray split = decryptXtsPlain64(enc, pwKey, ((afLen + 511) / 512) * 512);
        if (split.size() < afLen) { r.error = QStringLiteral("key material decryption failed"); continue; }
        r.usable = true;
        const QByteArray master = afMerge(split.left(afLen), int(keyBytes), int(stripes), hashName);
        if (master.size() != int(keyBytes)) { r.error = QStringLiteral("key material merge failed"); continue; }
        const QByteArray got = pbkdf2(master, mkSalt, mkIter, hashName, mkDigest.size());
        if (!got.isEmpty() && CRYPTO_memcmp(got.constData(), mkDigest.constData(), size_t(mkDigest.size())) == 0) {
            r.matched = true;
            r.error.clear();
            return r;
        }
    }
    return r;
}

// --- BitLocker ---
// BitLocker protects the volume master key (VMK) with the user's password like this: hash the
// password (SHA-256 twice over its UTF-16LE form), stretch that through 2^20 rounds of SHA-256 over
// an 88-byte chain, and AES-256-CCM-decrypt the stored VMK with the result. The CCM step carries a
// MAC, so a wrong password fails the MAC: that failure (or pass) is the whole test. Same OpenSSL
// primitives, no Windows BitLocker API, so it runs anywhere.

QByteArray sha256(const unsigned char *data, size_t len)
{
    QByteArray out(32, Qt::Uninitialized);
    unsigned int n = 0;
    if (EVP_Digest(data, len, reinterpret_cast<unsigned char *>(out.data()), &n, EVP_sha256(), nullptr) != 1)
        return {};
    return out;
}

QByteArray bitlkStretch(const QByteArray &userHash, const QByteArray &salt)
{
    unsigned char chain[88];
    std::memset(chain, 0, sizeof(chain));
    std::memcpy(chain + 32, userHash.constData(), 32); // the password hash stays fixed
    std::memcpy(chain + 64, salt.constData(), 16);
    quint64 count = 0;
    for (quint64 i = 0; i < 0x100000ULL; ++i) {
        unsigned int n = 0;
        // updated hash (bytes 0..32) = SHA-256 of the whole chain; input is read before output is
        // written, so hashing in place is safe.
        if (EVP_Digest(chain, sizeof(chain), chain, &n, EVP_sha256(), nullptr) != 1)
            return {};
        ++count;
        qToLittleEndian(count, chain + 80);
    }
    return QByteArray(reinterpret_cast<char *>(chain), 32);
}

bool bitlkCcmVerify(const QByteArray &key, const QByteArray &nonce, const QByteArray &mac, const QByteArray &enc)
{
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx)
        return false;
    bool ok = false;
    int len = 0;
    QByteArray out(enc.size(), Qt::Uninitialized);
    if (EVP_DecryptInit_ex(ctx, EVP_aes_256_ccm(), nullptr, nullptr, nullptr) == 1
        && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_CCM_SET_IVLEN, int(nonce.size()), nullptr) == 1
        && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_CCM_SET_TAG, int(mac.size()),
                               const_cast<char *>(mac.constData())) == 1
        && EVP_DecryptInit_ex(ctx, nullptr, nullptr,
                              reinterpret_cast<const unsigned char *>(key.constData()),
                              reinterpret_cast<const unsigned char *>(nonce.constData())) == 1
        && EVP_DecryptUpdate(ctx, nullptr, &len, nullptr, int(enc.size())) == 1) {
        // For CCM a non-positive return from this call means the MAC did not verify.
        const int r = EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char *>(out.data()), &len,
                                        reinterpret_cast<const unsigned char *>(enc.constData()), int(enc.size()));
        ok = (r > 0);
    }
    EVP_CIPHER_CTX_free(ctx);
    return ok;
}

bool bitlkCrack(const QByteArray &salt, const QByteArray &nonce, const QByteArray &mac,
                const QByteArray &enc, const QByteArray &passphrase)
{
    if (salt.size() != 16 || nonce.isEmpty() || mac.size() != 16 || enc.isEmpty())
        return false;
    const QString pw = QString::fromUtf8(passphrase);
    QByteArray u16;
    u16.reserve(pw.size() * 2);
    for (const QChar c : pw) {
        const ushort u = c.unicode();
        u16.append(char(u & 0xff));
        u16.append(char((u >> 8) & 0xff));
    }
    const QByteArray once = sha256(reinterpret_cast<const unsigned char *>(u16.constData()), size_t(u16.size()));
    if (once.size() != 32)
        return false;
    const QByteArray userHash = sha256(reinterpret_cast<const unsigned char *>(once.constData()), 32);
    if (userHash.size() != 32)
        return false;
    const QByteArray key = bitlkStretch(userHash, salt);
    if (key.size() != 32)
        return false;
    return bitlkCcmVerify(key, nonce, mac, enc);
}

// Read a little-endian integer from `b` at `off`, or 0 if it would run past the end.
quint16 le16(const QByteArray &b, int off)
{
    if (off < 0 || off + 2 > b.size())
        return 0;
    return qFromLittleEndian<quint16>(reinterpret_cast<const uchar *>(b.constData()) + off);
}

quint32 le32(const QByteArray &b, int off)
{
    if (off < 0 || off + 4 > b.size())
        return 0;
    return qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(b.constData()) + off);
}

// The password-protected VMK's parameters, pulled from one FVE metadata block.
struct BitlkParams {
    bool passwordProtector = false; // a VMK with a password protector was present
    QByteArray salt, nonce, mac, enc;
    bool complete() const { return salt.size() == 16 && nonce.size() == 12 && mac.size() == 16 && !enc.isEmpty(); }
};

// Walk a VMK entry (value type 0x8). If it is the password protector (0x2000), pull the stretch
// salt (value type 0x3) and the AES-CCM encrypted key (value type 0x5).
void parseVmk(const QByteArray &data, BitlkParams &out)
{
    if (le16(data, 26) != 0x2000) // protection type: 0x2000 = password
        return;
    out.passwordProtector = true;
    int pos = 28;
    while (pos + 8 <= data.size()) {
        const int entrySize = le16(data, pos);
        if (entrySize < 8 || pos + entrySize > data.size())
            break;
        const int valueType = le16(data, pos + 4);
        const QByteArray inner = data.mid(pos + 8, entrySize - 8);
        if (valueType == 0x3 && inner.size() >= 20) {       // stretch key: salt at bytes 4..20
            out.salt = inner.mid(4, 16);
        } else if (valueType == 0x5 && inner.size() >= 28) { // AES-CCM encrypted key
            out.nonce = inner.mid(0, 12);
            out.mac = inner.mid(12, 16);
            out.enc = inner.mid(28);
        }
        pos += entrySize;
    }
}

// Parse one 2048-byte FVE metadata block and return the password protector's parameters.
BitlkParams parseFveBlock(const QByteArray &block)
{
    BitlkParams out;
    int metadataSize = int(le32(block, 64)); // FVE metadata header starts at 64; size at its start
    if (metadataSize <= 0 || metadataSize > block.size())
        metadataSize = block.size();
    int pos = 112; // entries begin right after the 48-byte metadata header
    while (pos + 8 <= metadataSize) {
        const int entrySize = le16(block, pos);
        if (entrySize < 8 || pos + entrySize > block.size())
            break;
        const int valueType = le16(block, pos + 4);
        if (valueType == 0x8) // VMK
            parseVmk(block.mid(pos + 8, entrySize - 8), out);
        if (out.complete())
            break;
        pos += entrySize;
    }
    return out;
}

Result bitlk(DevReader &f, const QByteArray &passphrase)
{
    Result r;
    const QByteArray head = f.readAt(0, 11); // 3-byte boot jump + 8-byte signature
    if (head.size() < 11) {
        r.error = QStringLiteral("could not read the volume header");
        return r;
    }
    const QByteArray sig = head.mid(3, 8);
    int guidOffset = 0;
    if (sig == QByteArray("-FVE-FS-"))
        guidOffset = 0xa0;
    else if (sig == QByteArray("MSWIN4.1"))
        guidOffset = 0x1a8; // BitLocker To Go
    else {
        r.error = QStringLiteral("not a BitLocker volume");
        return r;
    }
    // After the 16-byte volume GUID come three 64-bit offsets to identical FVE metadata blocks.
    const QByteArray offs = f.readAt(quint64(guidOffset) + 16, 24);
    if (offs.size() < 24) {
        r.error = QStringLiteral("could not read the metadata offsets");
        return r;
    }
    for (int i = 0; i < 3; ++i) {
        const quint64 off = qFromLittleEndian<quint64>(reinterpret_cast<const uchar *>(offs.constData()) + i * 8);
        if (off == 0)
            continue;
        const QByteArray block = f.readAt(off, 2048);
        if (block.size() < 128)
            continue;
        const BitlkParams p = parseFveBlock(block);
        if (p.complete()) {
            r.usable = true;
            r.matched = bitlkCrack(p.salt, p.nonce, p.mac, p.enc, passphrase);
            return r;
        }
        if (p.passwordProtector) {
            // Found the protector but could not read every field - don't claim a confident "no".
            r.error = QStringLiteral("the BitLocker metadata could not be fully read");
            return r;
        }
    }
    r.error = QStringLiteral("this BitLocker volume has no password to recover (it may use only a TPM or a recovery key)");
    return r;
}

// --- VeraCrypt / TrueCrypt ---
// A VeraCrypt volume has nothing in the clear: the first 64 bytes are a random salt and the next 448
// are the header, encrypted with a key derived from the passphrase by PBKDF2. To test a passphrase
// we derive that key, AES-256-XTS-decrypt the header (as data unit 0), and look for the "VERA" (or
// "TRUE") magic plus the two CRC-32s the header stores. Magic and both CRCs together rule out a
// false match. Only AES volumes are covered - OpenSSL has no Serpent or Twofish, so VeraCrypt's
// cipher cascades are out of reach here (cryptsetup on Linux still does those).

quint32 crc32ieee(const unsigned char *data, size_t len)
{
    static quint32 table[256];
    static bool built = false;
    if (!built) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        built = true;
    }
    quint32 crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i)
        crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

// AES-256-XTS decrypt `enc` as a single data unit numbered 0 (16-byte zero tweak); key is 64 bytes.
QByteArray xtsUnit0(const QByteArray &enc, const QByteArray &key)
{
    if (key.size() != 64)
        return {};
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx)
        return {};
    unsigned char iv[16];
    std::memset(iv, 0, sizeof(iv));
    QByteArray out(enc.size(), Qt::Uninitialized);
    int len = 0;
    const bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_xts(), nullptr,
                                       reinterpret_cast<const unsigned char *>(key.constData()), iv) == 1
        && EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char *>(out.data()), &len,
                             reinterpret_cast<const unsigned char *>(enc.constData()), int(enc.size())) == 1;
    EVP_CIPHER_CTX_free(ctx);
    if (!ok)
        return {};
    out.resize(len);
    return out;
}

struct VeraPrf {
    const char *digest; // the OpenSSL name; some (RIPEMD160/WHIRLPOOL) may be absent, then skipped
    quint64 iters;      // VeraCrypt's non-system default for this hash, PIM 0
};

Result vera(DevReader &f, const QByteArray &passphrase)
{
    Result r;
    const QByteArray vol = f.readAt(0, 512);
    if (vol.size() < 512) {
        r.error = QStringLiteral("could not read the volume header");
        return r;
    }
    const QByteArray salt = vol.mid(0, 64);
    const QByteArray enc = vol.mid(64, 448);
    static const VeraPrf prfs[] = {
        {"SHA512", 500000}, {"SHA256", 500000}, {"BLAKE2S-256", 500000},
        {"RIPEMD160", 655331}, {"WHIRLPOOL", 500000},
    };
    r.usable = true; // the header can be read and tested, so a non-match is a confident "no"
    for (const VeraPrf &prf : prfs) {
        const QByteArray key = pbkdf2(passphrase, salt, prf.iters, QByteArray(prf.digest), 64);
        if (key.size() != 64)
            continue; // this digest isn't in the OpenSSL build
        const QByteArray h = xtsUnit0(enc, key);
        if (h.size() != 448)
            continue;
        if (!h.startsWith(QByteArray("VERA")) && !h.startsWith(QByteArray("TRUE")))
            continue;
        const auto u = reinterpret_cast<const uchar *>(h.constData());
        const quint32 crcKeys = qFromBigEndian<quint32>(u + 8);    // over decrypted bytes 192..447
        const quint32 crcHdr = qFromBigEndian<quint32>(u + 188);   // over decrypted bytes 0..187
        if (crc32ieee(u, 188) == crcHdr && crc32ieee(u + 192, 256) == crcKeys) {
            r.matched = true;
            return r;
        }
    }
    return r; // usable, not matched: wrong passphrase (or a cipher cascade we can't do)
}

} // namespace

Format detect(const QString &path)
{
    DevReader f;
    if (!f.open(path))
        return Format::Unknown;
    const QByteArray head = f.readAt(0, 16);
    if (head.startsWith(QByteArray("LUKS\xba\xbe", 6))) {
        const quint16 version = qFromBigEndian<quint16>(reinterpret_cast<const uchar *>(head.constData()) + 6);
        return version == 1 ? Format::Luks1 : version == 2 ? Format::Luks2 : Format::Unknown;
    }
    // BitLocker's "-FVE-FS-" signature (or "MSWIN4.1" for BitLocker To Go) sits after a 3-byte jump.
    if (head.size() >= 11) {
        const QByteArray sig = head.mid(3, 8);
        if (sig == QByteArray("-FVE-FS-") || sig == QByteArray("MSWIN4.1"))
            return Format::BitLocker;
    }
    return Format::Unknown;
}

Result luksTest(const QString &path, const QByteArray &passphrase)
{
    Result r;
    DevReader f;
    if (!f.open(path)) {
        r.error = QStringLiteral("could not open the drive (%1)").arg(path);
        return r;
    }
    switch (detect(path)) {
    case Format::Luks2: return luks2(f, passphrase);
    case Format::Luks1: return luks1(f, passphrase);
    case Format::BitLocker:
    case Format::Unknown: break;
    }
    r.error = QStringLiteral("not a LUKS drive");
    return r;
}

Result bitlkTest(const QString &path, const QByteArray &passphrase)
{
    Result r;
    DevReader f;
    if (!f.open(path)) {
        r.error = QStringLiteral("could not open the drive (%1)").arg(path);
        return r;
    }
    return bitlk(f, passphrase);
}

Result bitlkTestHash(const QString &hash, const QByteArray &passphrase)
{
    Result r;
    // $bitlocker$<ver>$<saltlen>$<salt>$<iter>$<noncelen>$<nonce>$<datalen>$<mac+data>
    const QStringList p = hash.split(QLatin1Char('$'));
    if (p.size() < 10 || p.at(1) != QLatin1String("bitlocker")) {
        r.error = QStringLiteral("not a $bitlocker$ hash");
        return r;
    }
    const QByteArray salt = QByteArray::fromHex(p.at(4).toLatin1());
    const QByteArray nonce = QByteArray::fromHex(p.at(7).toLatin1());
    const QByteArray data = QByteArray::fromHex(p.at(9).toLatin1());
    if (salt.size() != 16 || nonce.isEmpty() || data.size() < 17) {
        r.error = QStringLiteral("could not parse the $bitlocker$ hash");
        return r;
    }
    r.usable = true;
    r.matched = bitlkCrack(salt, nonce, data.mid(0, 16), data.mid(16), passphrase);
    return r;
}

Result veraTest(const QString &path, const QByteArray &passphrase)
{
    Result r;
    DevReader f;
    if (!f.open(path)) {
        r.error = QStringLiteral("could not open the drive (%1)").arg(path);
        return r;
    }
    return vera(f, passphrase);
}

Result test(const QString &path, const QByteArray &passphrase)
{
    switch (detect(path)) {
    case Format::BitLocker:
        return bitlkTest(path, passphrase);
    case Format::Luks1:
    case Format::Luks2:
        return luksTest(path, passphrase);
    case Format::Unknown:
        break;
    }
    // No LUKS or BitLocker signature: it may be VeraCrypt, which keeps nothing in the clear.
    return veraTest(path, passphrase);
}

QString brute(const QString &path, const QString &wordlistPath, const std::atomic<bool> &cancel,
              const std::function<void(int)> &progress, bool *usable, QString *error)
{
    if (usable)
        *usable = false;
    QFile wl(wordlistPath);
    if (!wl.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("could not read the list of guesses");
        return {};
    }
    int tried = 0;
    bool anyUsable = false;
    QString lastError;
    while (!wl.atEnd()) {
        if (cancel.load())
            break;
        QByteArray line = wl.readLine();
        while (line.endsWith('\n') || line.endsWith('\r'))
            line.chop(1);
        if (line.isEmpty())
            continue;
        const Result r = test(path, line);
        if (r.usable)
            anyUsable = true;
        else
            lastError = r.error;
        if (r.matched) {
            if (usable)
                *usable = true;
            if (progress)
                progress(tried + 1);
            return QString::fromUtf8(line);
        }
        if ((++tried % 16) == 0 && progress)
            progress(tried);
    }
    if (usable)
        *usable = anyUsable;
    if (error && !anyUsable)
        *error = lastError;
    return {};
}

} // namespace passverify

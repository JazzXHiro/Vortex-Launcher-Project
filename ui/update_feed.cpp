#include "update_feed.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#endif

using namespace Qt::StringLiterals;

namespace {

// Longer notes are cut: the prompt is not the place for them.
constexpr int kMaxNotes = 20000;
constexpr qint64 kMaxPackage = 4LL * 1024 * 1024 * 1024;

bool matches(const QString &text, const char *pattern) {
    static QHash<QByteArray, QRegularExpression> compiled;
    auto it = compiled.find(pattern);
    if (it == compiled.end())
        it = compiled.insert(pattern, QRegularExpression(QString::fromLatin1(pattern)));
    return it->match(text).hasMatch();
}

}  // namespace

QVersionNumber parseUpdateVersion(const QString &text) {
    static const QRegularExpression shape(u"\\Av?(\\d{1,6}(?:\\.\\d{1,6}){1,3})\\z"_s);
    const QRegularExpressionMatch match = shape.match(text.trimmed());
    if (!match.hasMatch())
        return {};
    return QVersionNumber::fromString(match.captured(1)).normalized();
}

bool updateIsNewer(const QString &offered, const QString &installed) {
    const QVersionNumber a = parseUpdateVersion(offered);
    const QVersionNumber b = parseUpdateVersion(installed);
    return !a.isNull() && !b.isNull() && QVersionNumber::compare(a, b) > 0;
}

std::optional<UpdateRelease> parseUpdateRelease(const QByteArray &json, bool allowHttp) {
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject())
        return std::nullopt;
    const QJsonObject object = doc.object();
    if (object.value("draft"_L1).toBool() || object.value("prerelease"_L1).toBool())
        return std::nullopt;

    UpdateRelease release;
    release.tag = object.value("tag_name"_L1).toString();
    if (parseUpdateVersion(release.tag).isNull())
        return std::nullopt;
    release.version = release.tag.trimmed();
    if (release.version.startsWith(u'v'))
        release.version.remove(0, 1);
    release.notes = cleanReleaseNotes(object.value("body"_L1).toString());
    for (const QJsonValue &value : object.value("assets"_L1).toArray()) {
        const QJsonObject asset = value.toObject();
        const QString name = asset.value("name"_L1).toString();
        const QUrl url(asset.value("browser_download_url"_L1).toString(), QUrl::StrictMode);
        const bool scheme = url.scheme() == "https"_L1 || (allowHttp && url.scheme() == "http"_L1);
        if (!name.isEmpty() && url.isValid() && scheme)
            release.assets.insert(name, url);
    }
    return release;
}

std::optional<UpdateManifest> parseUpdateManifest(const QByteArray &json) {
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject())
        return std::nullopt;
    const QJsonObject object = doc.object();
    if (object.value("format"_L1).toInt() != 1)
        return std::nullopt;

    UpdateManifest manifest;
    manifest.version = object.value("version"_L1).toString();
    if (parseUpdateVersion(manifest.version).isNull() || manifest.version.startsWith(u'v'))
        return std::nullopt;
    for (const QJsonValue &value : object.value("packages"_L1).toArray()) {
        const QJsonObject entry = value.toObject();
        UpdatePackage package;
        package.kind = entry.value("kind"_L1).toString();
        // A later version's idea; this one cannot use it.
        if (package.kind != "full"_L1 && package.kind != "app"_L1)
            continue;
        package.file = entry.value("file"_L1).toString();
        package.runtime = entry.value("runtime"_L1).toString();
        package.sha256 = entry.value("sha256"_L1).toString().toLower().toLatin1();
        package.size = entry.value("size"_L1).toInteger(-1);
        package.installedSize = entry.value("installedSize"_L1).toInteger(0);
        // The name only ever picks an asset, but one with a path in it is no
        // name of ours.
        if (!matches(package.file, "\\A[A-Za-z0-9][A-Za-z0-9._-]{0,80}\\.exe\\z")
            || !matches(QString::fromLatin1(package.sha256), "\\A[0-9a-f]{64}\\z")
            || package.size <= 0 || package.size > kMaxPackage
            || package.installedSize < 0 || package.installedSize > 4 * kMaxPackage
            || (package.kind == "app"_L1 && package.runtime.isEmpty()))
            return std::nullopt;
        manifest.packages.append(package);
    }
    if (manifest.packages.isEmpty())
        return std::nullopt;
    return manifest;
}

const UpdatePackage *chooseUpdatePackage(const UpdateManifest &manifest, const QString &runtime) {
    const UpdatePackage *full = nullptr;
    for (const UpdatePackage &package : manifest.packages) {
        if (package.kind == "app"_L1 && !runtime.isEmpty() && package.runtime == runtime)
            return &package;
        if (package.kind == "full"_L1 && !full)
            full = &package;
    }
    return full;
}

bool verifyUpdateSignature(const QByteArray &data, const QByteArray &signature,
                           const QByteArray &publicKey) {
#ifdef _WIN32
    const auto decode = [](const QByteArray &hex) {
        const QByteArray trimmed = hex.trimmed();
        const QByteArray bytes = QByteArray::fromHex(trimmed);
        // fromHex() skips what is not hex; a key or signature with that in it
        // is not one.
        return bytes.toHex() == trimmed.toLower() ? bytes : QByteArray();
    };
    const QByteArray key = decode(publicKey);
    QByteArray sig = decode(signature);
    if (key.size() != 64 || sig.size() != 64)
        return false;

    BCRYPT_ECCKEY_BLOB header{};
    header.dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    header.cbKey = 32;
    QByteArray blob(reinterpret_cast<const char *>(&header), sizeof(header));
    blob += key;

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) != 0)
        return false;
    BCRYPT_KEY_HANDLE handle = nullptr;
    bool good = false;
    if (BCryptImportKeyPair(algorithm, nullptr, BCRYPT_ECCPUBLIC_BLOB, &handle,
                            reinterpret_cast<PUCHAR>(blob.data()),
                            static_cast<ULONG>(blob.size()), 0) == 0) {
        QByteArray hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        good = BCryptVerifySignature(handle, nullptr, reinterpret_cast<PUCHAR>(hash.data()),
                                     static_cast<ULONG>(hash.size()),
                                     reinterpret_cast<PUCHAR>(sig.data()),
                                     static_cast<ULONG>(sig.size()), 0) == 0;
        BCryptDestroyKey(handle);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return good;
#else
    (void)data; (void)signature; (void)publicKey;
    return false;
#endif
}

QString cleanReleaseNotes(const QString &notes) {
    QString text = notes;
    text.replace("\r\n"_L1, "\n"_L1);
    static const QRegularExpression comment(u"<!--.*?-->"_s,
                                            QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression picture(u"!\\[[^\\]]*\\](\\([^)]*\\)|\\[[^\\]]*\\])?"_s);
    text.remove(comment);
    text.remove(picture);
    if (text.size() > kMaxNotes) {
        text.truncate(kMaxNotes);
        text += u"…"_s;
    }
    text.replace(u'<', "&lt;"_L1);
    return text.trimmed();
}

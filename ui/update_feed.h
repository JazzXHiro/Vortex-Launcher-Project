#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QUrl>
#include <QVector>
#include <QVersionNumber>

#include <optional>

// What a release says about itself, and whether to believe it. No network and
// no files, so tests/update_test.cpp can try every bad answer.
//
// A release on GitHub carries update.json, naming the version and each
// installer's size and SHA-256, and update.json.sig, the signature over its
// exact bytes. GitHub's own answer only says where those files are: nothing
// from it is trusted beyond that.

// One installer in update.json.
struct UpdatePackage {
    QString    kind;            // "full", or "app" for Vortex's own files alone
    QString    file;            // the release asset's name
    QString    runtime;         // "app": the runtimes it needs installed already
    QByteArray sha256;          // lower-case hex
    qint64     size = 0;
    qint64     installedSize = 0;   // room the files take once unpacked
};

struct UpdateManifest {
    QString                version;
    QVector<UpdatePackage> packages;
};

// GitHub's answer for the latest release.
struct UpdateRelease {
    QString              tag;
    QString              version;   // the tag without its v
    QString              notes;
    QHash<QString, QUrl> assets;
};

// "v1.10.0" or "1.10" as a version; null for anything else, "1.7.0-beta"
// included. Trailing zeros go, so 1.7 and 1.7.0 are one version.
QVersionNumber parseUpdateVersion(const QString &text);
bool updateIsNewer(const QString &offered, const QString &installed);

// Nothing when the answer is not one release, or is a draft or pre-release.
std::optional<UpdateRelease> parseUpdateRelease(const QByteArray &json, bool allowHttp = false);
// Nothing when any part of it is missing or makes no sense.
std::optional<UpdateManifest> parseUpdateManifest(const QByteArray &json);

// The smaller package when this install's runtimes are the ones it was built
// against, otherwise the full one. Null when there is neither.
const UpdatePackage *chooseUpdatePackage(const UpdateManifest &manifest, const QString &runtime);

// signature is hex; so is publicKey, X then Y.
bool verifyUpdateSignature(const QByteArray &data, const QByteArray &signature,
                           const QByteArray &publicKey);

// Release notes made safe to show as Markdown: no HTML and no pictures, which
// would be fetched from wherever they point.
QString cleanReleaseNotes(const QString &notes);

#include "library_facts.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {

QJsonObject readObject(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

void writeObject(const QString &path, const QJsonObject &object) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return;
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    file.commit();
}

} // namespace

LibraryFacts::LibraryFacts(const std::filesystem::path &baseDir)
    : m_datesPath(QString::fromStdWString((baseDir / "library_added.json").wstring())),
      m_sizesPath(QString::fromStdWString((baseDir / "install_sizes.json").wstring())) {
    const QJsonObject dates = readObject(m_datesPath);
    m_installedSeen = dates.value("installedSeen").toBool();
    for (const QJsonValue &list : dates.value("ownedListsSeen").toArray())
        m_listsSeen.insert(list.toString());
    const QJsonObject added = dates.value("added").toObject();
    for (auto it = added.begin(); it != added.end(); ++it)
        m_added.insert(it.key(), it.value().toInteger());

    const QJsonObject sizes = readObject(m_sizesPath);
    for (auto it = sizes.begin(); it != sizes.end(); ++it) {
        const QJsonObject size = it.value().toObject();
        m_sizes.insert(it.key(), { size.value("bytes").toInteger(-1), size.value("at").toInteger() });
    }
}

QString LibraryFacts::steamKey(int appid) { return QStringLiteral("steam:%1").arg(appid); }
QString LibraryFacts::epicKey(const QString &appName) { return QStringLiteral("epic:") + appName; }
QString LibraryFacts::pathKey(const QString &installDir) {
    return QStringLiteral("path:") + installDir.toLower();
}

// When a game's folder or ROM file came to where it is, -1 when that is not
// known. Unpacking a ROM can give it the date stored in the archive (1996 is a
// common one), and nothing was in a folder before the folder itself was, so the
// later of the two dates is the nearer one.
static qint64 arrivedAt(const QString &path) {
    const QFileInfo game(path);
    const auto born = [](const QFileInfo &info) {
        const QDateTime at = info.birthTime();
        return at.isValid() ? at.toSecsSinceEpoch() : 0;
    };
    const qint64 own = game.exists() ? born(game) : 0;
    if (own <= 0) return -1;
    return std::max(own, born(QFileInfo(game.absolutePath())));
}

void LibraryFacts::recordInstalled(const std::vector<std::pair<QString, QString>> &games) {
    // A scan that found nothing is one that went wrong; it must not use up
    // the one time the games already here can be told from new ones.
    if (games.empty()) return;

    std::lock_guard<std::mutex> lock(m_mutex);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    bool changed = !m_installedSeen;
    for (const auto &[key, path] : games) {
        const auto known = m_added.constFind(key);
        if (known != m_added.constEnd() && *known != 0)
            continue;
        qint64 at = now;
        if (!m_installedSeen)
            at = arrivedAt(path);
        m_added.insert(key, at);
        changed = true;
    }
    m_installedSeen = true;
    if (changed) saveDates();
}

void LibraryFacts::recordOwned(const QString &list, const QStringList &keys) {
    if (keys.isEmpty()) return;

    std::lock_guard<std::mutex> lock(m_mutex);
    const bool first = !m_listsSeen.contains(list);
    const qint64 at = first ? 0 : QDateTime::currentSecsSinceEpoch();
    bool changed = first;
    for (const QString &key : keys) {
        if (m_added.contains(key))
            continue;
        m_added.insert(key, at);
        changed = true;
    }
    m_listsSeen.insert(list);
    if (changed) saveDates();
}

qint64 LibraryFacts::dateAdded(const QString &key) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return std::max<qint64>(0, m_added.value(key, 0));
}

qint64 LibraryFacts::installSize(const QString &installDir) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_sizes.value(installDir.toLower()).bytes;
}

bool LibraryFacts::sizeIsStale(const QString &installDir, qint64 maxAgeSeconds) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    const Size size = m_sizes.value(installDir.toLower());
    return size.bytes < 0 || QDateTime::currentSecsSinceEpoch() - size.at > maxAgeSeconds;
}

void LibraryFacts::setInstallSize(const QString &installDir, qint64 bytes) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_sizes.insert(installDir.toLower(), { bytes, QDateTime::currentSecsSinceEpoch() });
    saveSizes();
}

void LibraryFacts::forgetInstallSize(const QString &installDir) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_sizes.remove(installDir.toLower())) saveSizes();
}

void LibraryFacts::saveDates() const {
    QJsonObject added;
    for (auto it = m_added.constBegin(); it != m_added.constEnd(); ++it)
        added[it.key()] = it.value();
    QStringList lists(m_listsSeen.begin(), m_listsSeen.end());
    lists.sort();
    writeObject(m_datesPath, { { "installedSeen", m_installedSeen },
                               { "ownedListsSeen", QJsonArray::fromStringList(lists) },
                               { "added", added } });
}

void LibraryFacts::saveSizes() const {
    QJsonObject sizes;
    for (auto it = m_sizes.constBegin(); it != m_sizes.constEnd(); ++it)
        sizes[it.key()] = QJsonObject{ { "bytes", it->bytes }, { "at", it->at } };
    writeObject(m_sizesPath, sizes);
}

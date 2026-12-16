#include "Registry.h"
#include "../Certificate.h"
#include "../Storage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringDecoder>
#include <QUuid>

#include <algorithm>
#include <utility>

const QStringList Fields = {"Серийный номер", "Владелец", "Издатель", "Дата выдачи",
                            "Окончание действия", "Назначение", "Статус"};
const QStringList Statuses = {"Действующий", "Истёкший", "Отозванный", "Ещё не действует"};
const QStringList Sorts = {"Ближайшее окончание", "Дальнее окончание", "По имени владельца",
                           "Сначала новые", "По серийному номеру"};

namespace {
QString normalizedPath(const QString &path)
{
    const QFileInfo file(path);
    if (const auto actual = file.canonicalFilePath(); !actual.isEmpty())
        return actual;
    const auto parent = QFileInfo(file.absolutePath()).canonicalFilePath();
    return parent.isEmpty() ? file.absoluteFilePath() : QDir(parent).filePath(file.fileName());
}

QString csvQuote(QString text)
{
    text.replace('"', "\"\"");
    return '"' + text + '"';
}

QString decode(const std::string &value)
{
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text = decoder(QByteArrayView(value.data(), value.size()));
    if (decoder.hasError())
        throw std::runtime_error("В файле есть текст в неподдерживаемой кодировке.");
    return text;
}
}

Registry::Registry(QString home, QString socket, int port, const QString &queryFile)
    : session_(socket.isEmpty() ? QDir(home).filePath("socket") : socket, port, queryFile)
{
    protectedPaths_.append(normalizedPath(home));
    const QFileInfo endpoint(socket);
    if (endpoint.fileName() == "socket")
        protectedPaths_.append(normalizedPath(endpoint.absolutePath()));
}

void Registry::open(const QString &password)
{
    session_.open(password);
    try {
        session_.query("verify_connection");
    } catch (...) {
        session_.close();
        throw;
    }
}

void Registry::close()
{
    session_.close();
}

namespace {
QString sqlBool(bool value)
{
    return value ? "true" : "false";
}

QStringList ownerParameters(const QString &name)
{
    const auto owner = name.trimmed();
    if (owner.toUtf8().size() > static_cast<qsizetype>(MaxCertificateTextBytes) || owner.contains(QChar::Null))
        throw std::runtime_error("Проверьте длину имени владельца.");
    return {QDate::currentDate().toString(Qt::ISODate), owner.isEmpty() ? QString("") : owner};
}

QStringList parameters(const Filters &f)
{
    auto args = ownerParameters(f.owner);
    args << (f.status.isEmpty() ? QString("") : f.status) << sqlBool(f.expiring) << sqlBool(f.report);
    return args;
}

const QString &checkedVersion(const Row &row)
{
    if (QUuid::fromString(row.version).isNull())
        throw DatabaseError("40001");
    return row.version;
}
}

PageData Registry::page(const Filters &f, int index)
{
    PageData data;
    auto params = parameters(f);
    session_.transaction(TransactionMode::Snapshot, [&] {
        data.count = session_.query("count", params).at(0).at(0).toLongLong();
        data.index = std::clamp<qint64>(index, 0, std::max<qint64>(0, (data.count - 1) / PageSize));
        params << QString::number(f.sort) << QString::number(PageSize) << QString::number(qint64(data.index) * PageSize);
        for (auto row : session_.query("page", params)) {
            if (row.size() != FieldCount + 1)
                throw DatabaseError("42703");
            auto token = row.takeLast();
            data.rows.append(Row{std::move(row), std::move(token)});
        }
    });
    return data;
}

OwnerSummary Registry::summary(const QString &name)
{
    const auto args = ownerParameters(name);
    if (args.at(1).isEmpty())
        throw std::runtime_error("Введите имя владельца.");
    OwnerSummary out;
    for (const auto &row : session_.query("owner_summary", args)) {
        out.groups.insert(row[0], row[1].toLongLong());
        out.soon += row[2].toLongLong();
        if (!row[3].isNull())
            out.closest = QDate::fromString(row[3], Qt::ISODate);
    }
    return out;
}

void Registry::save(QStringList fields, bool revoked, const QString &version)
{
    if (fields.size() != Status)
        throw std::runtime_error("Заполните все поля.");
    for (auto &value : fields) {
        value = value.trimmed();
        if (value.isEmpty() || std::any_of(value.cbegin(), value.cend(), [](QChar c) {
                return c.unicode() < 32 || c.unicode() == 127;
            }))
            throw std::runtime_error("Заполните все поля и уберите управляющие символы.");
    }
    fields[SerialNumber] = fields[SerialNumber].toUpper();
    validate({fields[SerialNumber].toStdString(), fields[Owner].toStdString(), fields[Issuer].toStdString(),
              fields[IssueDate].toStdString(), fields[ExpirationDate].toStdString(),
              fields[Purpose].toStdString(), revoked});
    fields << sqlBool(revoked) << version;
    session_.query("save", fields);
}

void Registry::add(QStringList fields, bool revoked)
{
    save(std::move(fields), revoked, {});
}

void Registry::update(QStringList fields, bool revoked, const Row &original)
{
    save(std::move(fields), revoked, checkedVersion(original));
}

void Registry::remove(const Row &original)
{
    session_.query("delete", {checkedVersion(original)});
}

int Registry::importLegacy(const QString &path)
{
    int count = 0;
    session_.transaction(TransactionMode::Write, [&] {
        Reader reader(QFile::encodeName(path).toStdString());
        Certificate row;
        while (reader.next(row)) {
            add({decode(row.serialNumber), decode(row.owner), decode(row.issuer), decode(row.issueDate),
                 decode(row.expirationDate), decode(row.purpose)}, row.revoked);
            ++count;
        }
    });
    return count;
}

qint64 Registry::exportReport(const Filters &filters, const QString &path, bool csv)
{
    const auto target = normalizedPath(path);
    for (const auto &root : protectedPaths_)
        if (target == root || target.startsWith(root + '/'))
            throw std::runtime_error("Выберите папку за пределами каталога базы данных.");

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        throw std::runtime_error("Не удалось открыть файл для записи. Проверьте путь и права доступа.");
    const auto write = [&file](const QByteArray &data) {
        if (file.write(data) != data.size())
            throw std::runtime_error("Не удалось записать отчёт.");
    };
    qint64 count = 0;
    auto args = parameters(filters);
    args << QString::number(filters.sort);
    session_.transaction(TransactionMode::Snapshot, [&] {
        if (csv) {
            QStringList titles;
            for (const auto &title : Fields)
                titles << csvQuote(title);
            write(QByteArray::fromHex("efbbbf") + titles.join(',').toUtf8() + "\r\n");
        } else {
            write("[");
        }
        session_.query("open_export", args);
        for (auto batch = session_.query("fetch_export"); !batch.isEmpty(); batch = session_.query("fetch_export")) {
            for (auto row : batch) {
                if (csv) {
                    const QString prefixes = "=+-@＝＋－＠";
                    for (auto &value : row) {
                        const auto trimmed = value.trimmed();
                        if (!trimmed.isEmpty() && prefixes.contains(trimmed.front()))
                            value.prepend('\'');
                        value = csvQuote(value);
                    }
                    write(row.join(',').toUtf8() + "\r\n");
                } else {
                    QJsonObject object;
                    for (qsizetype i = 0; i < Fields.size(); ++i)
                        object.insert(Fields[i], row.at(i));
                    write((count ? ",\n" : "\n") + QJsonDocument(object).toJson(QJsonDocument::Compact));
                }
                ++count;
            }
        }
        if (!csv)
            write("\n]\n");
    });
    if (!file.commit())
        throw std::runtime_error("Не удалось сохранить отчёт. Проверьте путь и права доступа.");
    return count;
}

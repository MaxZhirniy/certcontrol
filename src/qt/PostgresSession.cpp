#include "PostgresSession.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

#include <libpq-fe.h>
#include <utility>
#include <vector>

PostgresSession::PostgresSession(QString socket, int port, const QString &queryFile)
    : socket_(std::move(socket)),
      port_(port), connection_(nullptr, PQfinish)
{
    if (!QDir::isAbsolutePath(socket_) || socket_.contains(',') || port_ < 1 || port_ > 65535)
        throw std::runtime_error("Укажите один абсолютный путь к локальному сокету и допустимый номер порта.");

    QFile source(queryFile);
    if (!source.open(QIODevice::ReadOnly))
        throw std::runtime_error("Не удалось открыть файл SQL-запросов.");
    const auto sql = QString::fromUtf8(source.readAll());
    const QRegularExpression header(R"re(^-- name: ([a-z_]+)[ \t]*\r?$)re",
                                    QRegularExpression::MultilineOption);
    auto matches = header.globalMatch(sql);
    auto current = matches.hasNext() ? matches.next() : QRegularExpressionMatch{};
    while (current.hasMatch()) {
        const auto next = matches.hasNext() ? matches.next() : QRegularExpressionMatch{};
        const auto end = next.hasMatch() ? next.capturedStart() : sql.size();
        statements_.insert(current.captured(1), sql.mid(current.capturedEnd(), end - current.capturedEnd()).trimmed().toUtf8());
        current = next;
    }
}

PostgresSession::~PostgresSession() = default;

void PostgresSession::open(const QString &password)
{
    close();
    auto secret = password.toUtf8();
    if (secret.isEmpty() || secret.contains('\0') || secret.size() > 1024)
        throw DatabaseError("28P01");
    const auto socket = socket_.toUtf8();
    const auto port = QByteArray::number(port_);
    const char *keys[] = {"host", "port", "dbname", "user", "password", "connect_timeout",
                          "require_auth", "passfile", "service", "options", nullptr};
    const char *values[] = {socket.constData(), port.constData(), "certcontrol", "certcontrol_operator",
                            secret.constData(), "4", "scram-sha-256", "/dev/null", "",
                            "-c search_path=pg_catalog", nullptr};
    connection_.reset(PQconnectdbParams(keys, values, 0));
    secret.fill('\0');
    if (!connection_ || PQstatus(connection_.get()) != CONNECTION_OK) {
        const bool sentPassword = connection_ && PQconnectionUsedPassword(connection_.get());
        close();
        throw DatabaseError(sentPassword ? "28P01" : "08001");
    }
    if (PQsetClientEncoding(connection_.get(), "UTF8") != 0) {
        close();
        throw DatabaseError("08001");
    }
}

void PostgresSession::close()
{
    connection_.reset();
}

PostgresSession::Result PostgresSession::query(const QString &name, const QStringList &values)
{
    if (!connection_)
        throw DatabaseError("08003");
    const auto statement = statements_.constFind(name);
    if (statement == statements_.cend() || statement.value().isEmpty())
        throw std::runtime_error("В файле SQL отсутствует необходимый запрос.");
    std::vector<QByteArray> encoded;
    std::vector<const char *> params;
    encoded.reserve(values.size());
    params.reserve(values.size());
    for (const auto &value : values) {
        encoded.push_back(value.toUtf8());
        params.push_back(value.isNull() ? nullptr : encoded.back().constData());
    }
    const std::unique_ptr<PGresult, decltype(&PQclear)> result(
        PQexecParams(connection_.get(), statement.value().constData(), params.size(), nullptr,
                     params.data(), nullptr, nullptr, 0), PQclear);
    if (!result)
        throw DatabaseError("08006");
    const auto status = PQresultStatus(result.get());
    if (status != PGRES_TUPLES_OK && status != PGRES_COMMAND_OK) {
        const auto state = PQresultErrorField(result.get(), PG_DIAG_SQLSTATE);
        throw DatabaseError(state ? QString::fromLatin1(state) :
                            PQstatus(connection_.get()) == CONNECTION_OK ? QString{} : QString("08006"));
    }
    Result rows;
    for (int i = 0; i < PQntuples(result.get()); ++i) {
        QStringList row;
        for (int j = 0; j < PQnfields(result.get()); ++j)
            row.append(PQgetisnull(result.get(), i, j) ? QString{} :
                       QString::fromUtf8(PQgetvalue(result.get(), i, j), PQgetlength(result.get(), i, j)));
        rows.append(row);
    }
    return rows;
}

void PostgresSession::transaction(TransactionMode mode, const std::function<void()> &work)
{
    query(mode == TransactionMode::Snapshot ? "begin_snapshot" : "begin_write");
    try {
        work();
        query("commit");
    } catch (...) {
        try { query("rollback"); } catch (...) {}
        throw;
    }
}

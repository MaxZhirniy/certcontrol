#pragma once

#include <QHash>
#include <QStringList>
#include <QVector>
#include <functional>
#include <memory>
#include <stdexcept>

struct pg_conn;

struct DatabaseError : std::runtime_error {
    explicit DatabaseError(const QString &state) : std::runtime_error(state.toStdString()), state(state) {}
    QString state;
};

enum class TransactionMode { Snapshot, Write };

class PostgresSession {
public:
    using Result = QVector<QStringList>;

    PostgresSession(QString socket, int port, const QString &queryFile);
    ~PostgresSession();
    void open(const QString &password);
    void close();
    Result query(const QString &name, const QStringList &values = {});
    void transaction(TransactionMode mode, const std::function<void()> &work);

private:
    QString socket_;
    int port_;
    QHash<QString, QByteArray> statements_;
    std::unique_ptr<pg_conn, void (*)(pg_conn *)> connection_;
};

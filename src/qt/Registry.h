#pragma once

#include <QDate>
#include <QHash>
#include <QStringList>
#include <QVector>
#include "PostgresSession.h"

inline constexpr int PageSize = 25;
enum Field { SerialNumber, Owner, Issuer, IssueDate, ExpirationDate, Purpose, Status, FieldCount };
extern const QStringList Fields;
extern const QStringList Statuses;
extern const QStringList Sorts;

struct Filters {
    QString owner, status;
    bool expiring = false, report = false;
    int sort = 0;
};

struct Row {
    QStringList fields;
    QString version;
};

struct PageData {
    QVector<Row> rows;
    qint64 count = 0;
    int index = 0;
};

struct OwnerSummary {
    QHash<QString, qint64> groups;
    qint64 soon = 0;
    QDate closest;
};

class Registry {
public:
    Registry(QString home, QString socket, int port, const QString &queryFile);
    void open(const QString &password);
    void close();
    PageData page(const Filters &filters, int index = 0);
    OwnerSummary summary(const QString &owner);
    void add(QStringList fields, bool revoked);
    void update(QStringList fields, bool revoked, const Row &original);
    void remove(const Row &original);
    int importLegacy(const QString &path);
    qint64 exportReport(const Filters &filters, const QString &path, bool csv);

private:
    void save(QStringList fields, bool revoked, const QString &version);
    QStringList protectedPaths_;
    PostgresSession session_;
};

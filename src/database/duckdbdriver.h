#ifndef KLOGNG_DUCKDBDRIVER_H
#define KLOGNG_DUCKDBDRIVER_H

/*
 * KLogNG: DuckDB driver for Qt SQL (QDUCKDB).
 *
 * KLogNG stores everything in DuckDB. Qt ships no DuckDB driver, so this one
 * sits on the DuckDB C API and plugs into QSqlDatabase / QSqlQuery /
 * QSqlTableModel.
 *
 *   DuckDBDriver::registerDriver();
 *   QSqlDatabase db = QSqlDatabase::addDatabase(DuckDBDriver::driverName());
 *   db.setDatabaseName("/path/logbook.duckdb");   // empty or ":memory:" = in memory
 *   db.open();
 *
 * Every QSqlDatabase connection gets its own DuckDB connection, but all
 * connections to the same file inside one process share one DuckDB database
 * instance (DuckDB allows only one instance per file per process).
 *
 * What callers must know:
 *   - There is no lastInsertId(). Use  INSERT ... RETURNING id.
 *   - Integers come back as qlonglong, floating point as double, text and
 *     date/time types as QString, BLOB as QByteArray, SQL NULL as a typed null.
 */

#include <QSqlDriver>
#include <QSqlError>
#include <QSqlResult>
#include <QString>

class DuckDBDriverPrivate;

class DuckDBDriver : public QSqlDriver
{
public:
    static const char *driverName() { return "QDUCKDB"; }
    // Safe to call any number of times.
    static void registerDriver();
    // True when the statement failed on a UNIQUE / PRIMARY KEY / NOT NULL / CHECK constraint.
    static bool isConstraintViolation(const QSqlError &error);

    explicit DuckDBDriver(QObject *parent = nullptr);
    ~DuckDBDriver() override;

    bool hasFeature(DriverFeature f) const override;
    bool open(const QString &db, const QString &user, const QString &password,
              const QString &host, int port, const QString &connOpts) override;
    void close() override;
    QSqlResult *createResult() const override;

    bool beginTransaction() override;
    bool commitTransaction() override;
    bool rollbackTransaction() override;

    QStringList tables(QSql::TableType type) const override;
    QSqlRecord record(const QString &tableName) const override;
    QSqlIndex primaryIndex(const QString &tableName) const override;
    QString escapeIdentifier(const QString &identifier, IdentifierType type) const override;

private:
    friend class DuckDBResult;
    bool runStatement(const QString &sql);
    QList<QStringList> queryStrings(const QString &sql, int columns) const;
    void *connection() const;          // duckdb_connection

    DuckDBDriverPrivate *d;
};

#endif

#include "contestdb.h"
#include "database/duckdbdriver.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

ContestDB::ContestDB(const QString &dbPath, QObject *parent)
    : QObject(parent)
{
    QDir().mkpath(QFileInfo(dbPath).absolutePath());
    DuckDBDriver::registerDriver();
    connectionName = QStringLiteral("klogng_contests_%1").arg(reinterpret_cast<quintptr>(this));
    db = QSqlDatabase::addDatabase(DuckDBDriver::driverName(), connectionName);
    db.setDatabaseName(dbPath);
    if (!db.open())
    {
        err = db.lastError().text();
        return;
    }
    createSchema();
}

ContestDB::~ContestDB()
{
    if (db.isOpen())
        db.close();
    db = QSqlDatabase();
    QSqlDatabase::removeDatabase(connectionName);
}

bool ContestDB::createSchema()
{
    if (!db.isOpen())
        return false;

    QSqlQuery q(db);
    const QStringList statements = {
        QStringLiteral("CREATE SEQUENCE IF NOT EXISTS seq_contest_qso START 1"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS contest_qso ("
            " id INTEGER PRIMARY KEY DEFAULT nextval('seq_contest_qso'),"
            " contest_id VARCHAR NOT NULL,"
            " profile_id INTEGER,"
            " qso_date DATE NOT NULL,"
            " time_on TIME NOT NULL,"
            " band VARCHAR,"
            " mode VARCHAR,"
            " freq DOUBLE,"
            " call VARCHAR NOT NULL,"
            " rst_sent VARCHAR,"
            " rst_rcvd VARCHAR,"
            " exch_sent VARCHAR,"
            " exch_rcvd VARCHAR,"
            " serial_sent INTEGER,"
            " serial_rcvd INTEGER,"
            " round INTEGER,"
            " points INTEGER DEFAULT 0,"
            " is_mult BOOLEAN DEFAULT FALSE,"
            " is_dupe BOOLEAN DEFAULT FALSE,"
            " exported BOOLEAN DEFAULT FALSE)")
    };
    for (const QString &sql : statements)
    {
        if (!q.exec(sql))
        {
            err = q.lastError().text();
            return false;
        }
    }
    return true;
}

bool ContestDB::addQso(const QString &contestId, int profileId, const QString &date,
                       const QString &time, const QString &band, const QString &mode,
                       const QString &call, const QString &rstSent, const QString &rstRcvd,
                       const QString &exchSent, const QString &exchRcvd, int round)
{
    if (!db.isOpen())
    {
        err = QStringLiteral("no connection");
        return false;
    }
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "INSERT INTO contest_qso (contest_id, profile_id, qso_date, time_on, band, mode, \"call\", "
        "rst_sent, rst_rcvd, exch_sent, exch_rcvd, round) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(contestId);
    q.addBindValue(profileId);
    q.addBindValue(date);
    q.addBindValue(time);
    q.addBindValue(band);
    q.addBindValue(mode);
    q.addBindValue(call);
    q.addBindValue(rstSent);
    q.addBindValue(rstRcvd);
    q.addBindValue(exchSent);
    q.addBindValue(exchRcvd);
    q.addBindValue(round);
    if (!q.exec())
    {
        err = q.lastError().text();
        return false;
    }
    return true;
}

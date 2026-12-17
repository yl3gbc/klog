/***************************************************************************
                          database.cpp  -  description
                             -------------------
    begin                : sept 2011
    copyright            : (C) 2011 by Jaime Robles
    email                : jaime@robles.es
 ***************************************************************************/

/*****************************************************************************
 * This file is part of KLog.                                                *
 *                                                                           *
 *    KLog is free software: you can redistribute it and/or modify           *
 *    it under the terms of the GNU General Public License as published by   *
 *    the Free Software Foundation, either version 3 of the License, or      *
 *    (at your option) any later version.                                    *
 *                                                                           *
 *    KLog is distributed in the hope that it will be useful,                *
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of         *
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See thbe          *
 *    GNU General Public License for more details.                           *
 *                                                                           *
 *    You should have received a copy of the GNU General Public License      *
 *    along with KLog.  If not, see <https://www.gnu.org/licenses/>.         *
 *                                                                           *
 *****************************************************************************/

#include "database.h"
#include "../adif.h"
#include "../profilemanager.h"
#include "db_adif_primary_subdvisions_data.h"
//#include <qDebug>

DataBase::DataBase(const QString &_parentClass, const QString &_DBName)
{
    Q_UNUSED(_parentClass);
    //qDebug() << Q_FUNC_INFO << _parentClass << " / Name = " << _DBName ;
    logLevel = None;
    constrid = 1;
    created = false;
    //qDebug() << Q_FUNC_INFO <<  " 001";
    util = new Utilities(Q_FUNC_INFO);
    //qDebug() << Q_FUNC_INFO <<  " 003";
    //Utilities util(Q_FUNC_INFO);
    softVersion = util->getVersion();
    //qDebug() << Q_FUNC_INFO <<  " 004";
    dbName = _DBName;
    //qDebug() << Q_FUNC_INFO <<  " dbName: " << dbName ;
    dbVersion = DBVersionf;
    //qDebug() << Q_FUNC_INFO <<  " 005";
    exe = new QueryExecutor(Q_FUNC_INFO);
    if (!createConnection(QString(Q_FUNC_INFO)+"1"))
    {
        //qDebug() << Q_FUNC_INFO <<  " 006:Could not create a connection";
        return;
    }
    //qDebug() << Q_FUNC_INFO <<  " 010";
    //qDebug() << Q_FUNC_INFO << " - connection Name: " << dbConnectionName ;
    //qDebug() << Q_FUNC_INFO << " - DB Name: " << db.databaseName() ;
    insertPreparedQueries.clear();
    insertQueryFields.clear();
    //qDebug() << Q_FUNC_INFO << " - END" ;
}

DataBase::DataBase(const QString &_parentClass, const QString &_softVersion, const QString &_DBName)
{
    Q_UNUSED(_parentClass);
    //qDebug() << Q_FUNC_INFO << "  - : " << _parentClass << "/" << _softVersion << " / Name = " << _DBName ;
    //TODO: Sometimes the DB is created without the proper calling (without passing softVersion)
    logLevel = None;
    constrid = 2;
    created = false;
    dbVersion = DBVersionf;
    softVersion = _softVersion;
    //inMemoryOnly = inmemoryonly;
    latestReaded = 0.0f;
    util = new Utilities(Q_FUNC_INFO);
    util->setVersion(softVersion);

    dbName = _DBName;

    if (util->getVersionDouble()>0)
    {
        if (!createConnection(QString(Q_FUNC_INFO)+"2"))
            return;
    }
      //qDebug() << Q_FUNC_INFO << "  - - connection Name: " << dbConnectionName ;
       //qDebug() << Q_FUNC_INFO << "  - END";
    insertPreparedQueries.clear();
    insertQueryFields.clear();
    //qDebug() << Q_FUNC_INFO << "  - END";
}

DataBase::~DataBase()
{
    logEvent(Q_FUNC_INFO, "Start", Devel);
    delete(util);
    logEvent(Q_FUNC_INFO, "END", Debug);
    //qDebug() << Q_FUNC_INFO << " - Start";
}

QString DataBase::getSoftVersion()
{
    logEvent(Q_FUNC_INFO, "Start", Devel);
    QSqlQuery query;

    QString stringQuery ("SELECT MAX (softversion) FROM softwarecontrol");
    bool sqlOK = query.exec(stringQuery);

    if (sqlOK)
    {
        query.next();
        if (query.isValid())
        {
            logEvent(Q_FUNC_INFO, "END-1", Debug);
            QString aux = (query.value(0)).toString();
            query.finish();
            return aux;
        }
        else
        {
            query.finish();
            logEvent(Q_FUNC_INFO, "END-2", Debug);
            return QString();
        }
    }
    else
    { //ERROR in Query execution
        queryErrorManagement(Q_FUNC_INFO, query.lastError().databaseText(), query.lastError().text(), query.lastQuery());
        query.finish();
        logEvent(Q_FUNC_INFO, "END-3", Debug);
        return QString();
    }
}

float DataBase::getDBVersion()
{
    logEvent(Q_FUNC_INFO, "Start", Devel);
    QSqlQuery query;

    QString stringQuery ("SELECT MAX (dbversion) FROM softwarecontrol");
    bool sqlOK = query.exec(stringQuery);

    if (sqlOK)
    {
        query.next();
        if (query.isValid())
        {
            logEvent(Q_FUNC_INFO, "END-1", Debug);
            float version = (query.value(0)).toFloat(&sqlOK);
            query.finish();
            if (sqlOK)
                return version;
            return -1.3;
        }
        else
        {
            query.finish();
            logEvent(Q_FUNC_INFO, "END-2", Debug);
            return -1.1;
        }
    }
    else
    { //ERROR in Query execution
        queryErrorManagement(Q_FUNC_INFO, query.lastError().databaseText(), query.lastError().text(), query.lastQuery());
        query.finish();
        logEvent(Q_FUNC_INFO, "END-3", Debug);
        return -1.0;
    }
}

/*
 bool DataBase::setDir(const QString &_dir)
{
    dbDir = _dir;
    return true;
}
*/

QString DataBase::getDBName()
{
    logEvent(Q_FUNC_INFO, "Start-EndEND", Debug);
    return db.databaseName();
}

QStringList DataBase::getColumnNamesFromTable(const QString &_tableName)
{
    logEvent(Q_FUNC_INFO, "Start", Devel);
    if (_tableName != QLatin1String("log"))
        return QStringList();

    QSqlQuery query;
    query.prepare(QStringLiteral(
        "SELECT column_name FROM information_schema.columns "
        "WHERE table_schema = 'main' AND table_name = :table ORDER BY ordinal_position"));
    query.bindValue(QStringLiteral(":table"), _tableName);

    QStringList list;
    if (query.exec())
    {
        while (query.next())
        {
            const QString columnName = query.value(0).toString();
            // id and the profile references are not QSO (ADIF) fields
            if (columnName.isEmpty() || columnName == QLatin1String("id")
                || columnName == QLatin1String("profile_id") || columnName == QLatin1String("variant_id"))
                continue;
            list << columnName;
        }
    }
    else
    {
        queryErrorManagement(Q_FUNC_INFO, query.lastError().databaseText(), query.lastError().text(), query.lastQuery());
    }
    query.finish();
    logEvent(Q_FUNC_INFO, "END", Debug);
    return list;
}


void DataBase::compress()
{
    logEvent(Q_FUNC_INFO, "Start", Devel);
    if (!db.isOpen() && !db.open())
    {
        QMessageBox::warning(nullptr, QObject::tr("Database Error"), db.lastError().text());
    }
    else
    {
        // Writes the write-ahead log into the database file and reclaims the free space.
        execQuery(Q_FUNC_INFO, QStringLiteral("CHECKPOINT"));
    }
    logEvent(Q_FUNC_INFO, "END", Debug);
}


bool DataBase::reConnect(const QString &_DBName)
{
    logEvent(Q_FUNC_INFO, "Start", Devel);
    //qDebug() << Q_FUNC_INFO << " - Start";
    db.close();
    dbName = _DBName;
        //qDebug() << Q_FUNC_INFO << "  -  DB closed"  ;
        //qDebug() << Q_FUNC_INFO << "  -  DB: " << dbDir  ;
    bool sqlOK =  createConnection(Q_FUNC_INFO);
    if (!sqlOK)
    {
   // emit debugLog(Q_FUNC_INFO, "1", 7);
    }
    logEvent(Q_FUNC_INFO, "END", Debug);
    return sqlOK;
}

bool DataBase::createConnection(const QString &function, bool newDB)
{
    logEvent(Q_FUNC_INFO, "Start", Devel);
    Q_UNUSED(function);
    Q_UNUSED(newDB);

    if (!db.isOpen())
    {
        if (!db.isValid())
        {
            QSqlDatabase::removeDatabase(QStringLiteral("qt_sql_default_connection"));
            DuckDBDriver::registerDriver();
            db = QSqlDatabase::addDatabase(DuckDBDriver::driverName());
        }
        db.setDatabaseName(dbName);

        if (!db.open()) /* Flawfinder: ignore */
        {
            QMessageBox::warning(nullptr, QObject::tr("Database Error"), db.lastError().text());
            logEvent(Q_FUNC_INFO, "END-1", Debug);
            return false;
        }

        if (!isTheDBCreated())
        {
            if (!createDataBase())
            {
                logEvent(Q_FUNC_INFO, "END-2", Debug);
                return false;
            }
        }
    }

    logEvent(Q_FUNC_INFO, "END", Debug);
    return unMarkAllQSO();
}





bool DataBase::isTheDBCreated()
{
    logEvent(Q_FUNC_INFO, "Start", Devel);
    if (!isTheTableExisting(QStringLiteral("softwarecontrol")))
        return false;

    QSqlQuery query;
    if (!query.exec(QStringLiteral("SELECT count(id) FROM softwarecontrol")))
    {
        queryErrorManagement(Q_FUNC_INFO, query.lastError().databaseText(), query.lastError().text(), query.lastQuery());
        return false;
    }
    if (!query.next() || !query.isValid())
        return false;

    const int num = query.value(0).toInt();
    query.finish();
    return (num > 0);
}

bool DataBase::isTheTableExisting(const QString &_tableName)
{
    QSqlQuery query;
    query.prepare(QStringLiteral(
        "SELECT count(*) FROM information_schema.tables WHERE table_schema = 'main' AND table_name = :table"));
    query.bindValue(QStringLiteral(":table"), _tableName);
    if (!query.exec() || !query.next())
        return false;
    const bool exists = (query.value(0).toInt() > 0);
    query.finish();
    return exists;
}

bool DataBase::createTableWithId(const QString &_table, const QString &_columns)
{
    // Every table with a numeric id gets its own sequence (seq_<table>): DuckDB has no AUTOINCREMENT.
    // The table and the sequence are (re)created together.
    if (!execQuery(Q_FUNC_INFO, QStringLiteral("DROP TABLE IF EXISTS %1").arg(_table)))
        return false;
    if (!execQuery(Q_FUNC_INFO, QStringLiteral("DROP SEQUENCE IF EXISTS seq_%1").arg(_table)))
        return false;
    if (!execQuery(Q_FUNC_INFO, QStringLiteral("CREATE SEQUENCE seq_%1 START 1").arg(_table)))
        return false;
    return execQuery(Q_FUNC_INFO, QStringLiteral(
        "CREATE TABLE %1 (id INTEGER PRIMARY KEY DEFAULT nextval('seq_%1'), %2)").arg(_table, _columns));
}


bool DataBase::createTableLog()
{ // The one and only QSO table of the logbook.
    logEvent(Q_FUNC_INFO, "Start", Devel);

    // Dates are real TIMESTAMPs and numbers are real numbers. The references to
    // band, mode, entity ... are not declared as FOREIGN KEYs: DuckDB checks them
    // too eagerly (an UPDATE of an indexed column of a referenced row fails), so
    // the integrity is kept by the code (see ProfileManager and DataProxy_DuckDB).
    // profile_id / variant_id: the station profile (and its variant) of the QSO.
    const QString columns = QStringLiteral(
        "qso_date TIMESTAMP NOT NULL, "
        "call VARCHAR NOT NULL, "
        "rst_sent VARCHAR, "
        "rst_rcvd VARCHAR, "
        "bandid INTEGER NOT NULL, "
        "modeid INTEGER NOT NULL, "
        "cqz INTEGER, "
        "dxcc INTEGER, "
        "address VARCHAR, "
        "age DOUBLE, "
        "a_index DOUBLE, "
        "altitude DOUBLE, "
        "ant_az DOUBLE, "
        "ant_el DOUBLE, "
        "ant_path VARCHAR, "
        "arrl_sect VARCHAR, "
        "award_submitted VARCHAR, "
        "award_granted VARCHAR, "
        "band_rx INTEGER, "
        "checkcontest VARCHAR, "
        "class VARCHAR, "
        "clublog_qso_upload_date DATE, "
        "clublog_qso_upload_status VARCHAR, "
        "cnty VARCHAR, "
        "comment VARCHAR, "
        "cont VARCHAR, "
        "contacted_op VARCHAR, "
        "contest_id VARCHAR, "
        "country VARCHAR, "
        "credit_submitted VARCHAR, "
        "credit_granted VARCHAR, "
        "darc_dok VARCHAR, "
        "distance DOUBLE, "
        "email VARCHAR, "
        "eq_call VARCHAR, "
        "eqsl_qslrdate DATE, "
        "eqsl_qslsdate DATE, "
        "eqsl_qsl_rcvd VARCHAR, "
        "eqsl_qsl_sent VARCHAR, "
        "fists INTEGER, "
        "fists_cc INTEGER, "
        "force_init VARCHAR, "
        "freq VARCHAR, "
        "freq_rx VARCHAR, "
        "gridsquare VARCHAR, "
        "gridsquare_ext VARCHAR, "
        "hamlogeu_qso_upload_date DATE, "
        "hamlogeu_qso_upload_status VARCHAR, "
        "hamqth_qso_upload_date DATE, "
        "hamqth_qso_upload_status VARCHAR, "
        "hrdlog_qso_upload_date DATE, "
        "hrdlog_qso_upload_status VARCHAR, "
        "iota VARCHAR, "
        "iota_island_id INTEGER, "
        "ituz INTEGER, "
        "k_index INTEGER, "
        "lat VARCHAR, "
        "lon VARCHAR, "
        "lotw_qslrdate DATE, "
        "lotw_qslsdate DATE, "
        "lotw_qsl_rcvd VARCHAR, "
        "lotw_qsl_sent VARCHAR, "
        "max_bursts INTEGER, "
        "ms_shower VARCHAR, "
        "my_altitude DOUBLE, "
        "my_antenna VARCHAR, "
        "my_arrl_sect VARCHAR, "
        "my_city VARCHAR, "
        "my_cnty VARCHAR, "
        "my_country INTEGER, "
        "my_cq_zone INTEGER, "
        "my_dxcc INTEGER, "
        "my_fists INTEGER, "
        "my_gridsquare VARCHAR, "
        "my_gridsquare_ext VARCHAR, "
        "my_iota VARCHAR, "
        "my_iota_island_id INTEGER, "
        "my_itu_zone INTEGER, "
        "my_lat VARCHAR, "
        "my_lon VARCHAR, "
        "my_name VARCHAR, "
        "my_pota_ref VARCHAR, "
        "my_postal_code VARCHAR, "
        "my_rig VARCHAR, "
        "my_sig VARCHAR, "
        "my_sig_info VARCHAR, "
        "my_sota_ref VARCHAR, "
        "my_state VARCHAR, "
        "my_street VARCHAR, "
        "my_usaca_counties VARCHAR, "
        "my_vucc_grids VARCHAR, "
        "my_wwff_ref VARCHAR, "
        "name VARCHAR, "
        "notes VARCHAR, "
        "nr_bursts INTEGER, "
        "nr_pings INTEGER, "
        "operator VARCHAR, "
        "owner_callsign VARCHAR, "
        "pfx VARCHAR, "
        "pota_ref VARCHAR, "
        "precedence VARCHAR, "
        "prop_mode VARCHAR, "
        "public_key VARCHAR, "
        "qrzcom_qso_upload_date DATE, "
        "qrzcom_qso_upload_status VARCHAR, "
        "qslmsg VARCHAR, "
        "qslrdate DATE, "
        "qslsdate DATE, "
        "qsl_rcvd VARCHAR, "
        "qsl_sent VARCHAR, "
        "qsl_rcvd_via VARCHAR, "
        "qsl_sent_via VARCHAR, "
        "qsl_via VARCHAR, "
        "qso_complete VARCHAR, "
        "qso_random VARCHAR, "
        "qth VARCHAR, "
        "region VARCHAR, "
        "rig VARCHAR, "
        "rx_pwr DOUBLE, "
        "sat_mode VARCHAR, "
        "sat_name VARCHAR, "
        "sfi INTEGER, "
        "sig VARCHAR, "
        "sig_info VARCHAR, "
        "silent_key VARCHAR, "
        "skcc VARCHAR, "
        "sota_ref VARCHAR, "
        "srx_string VARCHAR, "
        "srx INTEGER, "
        "stx_string VARCHAR, "
        "stx INTEGER, "
        "state VARCHAR, "
        "station_callsign VARCHAR, "
        "submode INTEGER, "
        "swl VARCHAR, "
        "ten_ten INTEGER, "
        "tx_pwr DOUBLE, "
        "uksmg INTEGER, "
        "usaca_counties VARCHAR, "
        "ve_prov VARCHAR, "
        "vucc_grids VARCHAR, "
        "web VARCHAR, "
        "wwff_ref VARCHAR, "
        "qso_date_off TIMESTAMP, "
        "marked VARCHAR, "
        "lognumber INTEGER NOT NULL, "
        "profile_id INTEGER, "
        "variant_id INTEGER, "
        // Keyed on submode (the specific submode worked, e.g. FT4), not modeid (the ADIF
        // parent mode, e.g. MFSK): modeid is shared by every submode of the same ADIF
        // family, so keying on it collapses genuinely different QSOs (see issue #1119).
        "UNIQUE (call, qso_date, bandid, submode, lognumber)");

    if (!createTableWithId(QStringLiteral("log"), columns))
    {
        logEvent(Q_FUNC_INFO, "END-1", Debug);
        return false;
    }
    const bool ok = createLogIndexes();
    logEvent(Q_FUNC_INFO, "END", Debug);
    return ok;
}

bool DataBase::createLogIndexes()
{
    // bandid/modeid/submode/lognumber back every "active bands/modes in this log" query
    // (getBandsInLog, getModesInLog, getSubModesInLog) and the duplicate-QSO lookups --
    // without an index each of those is a full table scan, and they run repeatedly (e.g.
    // every time the Settings dialog opens or closes). IF NOT EXISTS: this runs both
    // right after a fresh "log" table is created and after recreateTableLog() rebuilds
    // it, and by design always targets the literal "log" name, never "logtemp", so a
    // pre-existing index here just means an earlier call already did the job.
    const QStringList indexQueries = {
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_log_bandid ON log (bandid)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_log_modeid ON log (modeid)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_log_submode ON log (submode)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_log_lognumber ON log (lognumber)")
    };
    for (const QString &indexQuery : indexQueries)
    {
        if (!execQuery(Q_FUNC_INFO, indexQuery))
            return false;
    }
    return true;
}

bool DataBase::createDataBase()
{
    logEvent(Q_FUNC_INFO, "Start: " +  QString::number(constrid) , Debug);

    // One transaction: either the whole logbook structure exists or nothing does.
    if (!db.transaction())
        return false;

    const bool ok =
        createTableWithId(QStringLiteral("softwarecontrol"), QStringLiteral(
                "dateupgrade VARCHAR NOT NULL, "
                "softversion VARCHAR NOT NULL, "
                "dbversion DOUBLE NOT NULL"))      &&
        createTableBand()                           &&
        populateTableBand()                         &&
        createTableMode()                           &&
        populateTableMode()                         &&
        createTableSatellites()                     &&
        populateTableSatellites()                   &&
        createTableLog()                            &&
        createTableEntity()                         &&
        createTablePrimarySubdivisions()            &&
        createAndPopulateARRLSectEnumeration()      &&
        createTableQSL_Via_enumeration()            &&
        populateTableQSL_Via_enumeration()          &&
        createTablePropModes()                      &&
        createTableLogs()                           &&
        createAndPopulateContinents()               &&
        createAndPopulateAnt_path_enumeration()     &&
        createTableContest()                        &&
        populateContestData()                       &&
        createAndPopulateAwardEnumeration()         &&
        populatePropagationModes()                  &&
        createTableWithId(QStringLiteral("contestcategory"), QStringLiteral(
                "shortname VARCHAR NOT NULL, name VARCHAR NOT NULL"))   &&
        createTableWithId(QStringLiteral("prefixesofentity"), QStringLiteral(
                "prefix VARCHAR NOT NULL, "
                "dxcc INTEGER NOT NULL, "
                "cqz INTEGER NOT NULL, "
                "ituz INTEGER NOT NULL, "
                "UNIQUE (prefix, dxcc)"))                               &&
        ProfileManager().ensureSchema()             &&   // profiles, variants, clubs: part of the logbook
        updateDBVersion(softVersion, QString::number(DBVersionf));

    if (!ok)
    {
        db.rollback();
        logEvent(Q_FUNC_INFO, "END-1", Debug);
        return false;
    }
    if (!db.commit())
    {
        logEvent(Q_FUNC_INFO, "END-2", Debug);
        return false;
    }
    logEvent(Q_FUNC_INFO, "END", Debug);
    return true;
}

bool DataBase::updateIfNeeded()
{
    // The KLogNG logbook is created complete (see createDataBase()); there are no
    // older structures to convert. A newer logbook than this program knows is refused.
    latestReaded = getDBVersion();
    return (latestReaded <= DBVersionf);
}


bool DataBase::createTablePrimarySubdivisions()
{
    /*
     * dxcc           ADIF DXCC entity code          : 281
     * name           subdivision name               : Madrid
     * shortname      subdivision short name         : M
     * prefix         subdivision main prefix        : EA4
     * cqz / ituz     CQ and ITU zones               : 14 / 37
     * regionalgroup  subdivision group              : Comunidad de Madrid
     * regionalid     Oblast in Russia or any other id
     * start_date / end_date / deleted               : validity of the subdivision
     */
    return createTableWithId(QStringLiteral("primary_subdivisions"), QStringLiteral(
        "dxcc INTEGER NOT NULL, "
        "name VARCHAR NOT NULL, "
        "shortname VARCHAR NOT NULL, "
        "prefix VARCHAR, "
        "cqz INTEGER NOT NULL, "
        "ituz INTEGER NOT NULL, "
        "regionalgroup VARCHAR, "
        "regionalid INTEGER, "
        "start_date VARCHAR, "
        "end_date VARCHAR, "
        "deleted VARCHAR, "
        "UNIQUE (dxcc, shortname, name, cqz, ituz)"));
}

bool DataBase::populateTablePrimarySubdivisions()
{
    if (!doesEntityTablehaveData())
        return false;
    // One transaction for the thousands of rows: much faster and all-or-nothing.
    if (!db.transaction())
        return false;
    DB_ADIF_Primary_Subdvisions_data primarySubDivisions(Q_FUNC_INFO);
    if (!primarySubDivisions.addData())
    {
        db.rollback();
        return false;
    }
    return db.commit();
}

bool DataBase::unMarkAllQSO()
{
    //qDebug() << Q_FUNC_INFO;
    QString stringQuery = QString("UPDATE log SET marked = 'N' WHERE marked != 'N'");
    return execQuery(Q_FUNC_INFO, stringQuery);
}


bool DataBase::createTableLogs()
{
    return createTableWithId(QStringLiteral("logs"), QStringLiteral(
        "logdate VARCHAR, "
        "stationcall VARCHAR NOT NULL, "
        "operators VARCHAR, "
        "comment VARCHAR, "
        "logtype VARCHAR, "
        "logtypen INTEGER"));
}

bool DataBase::createTablePropModes()
{
    return createTableWithId(QStringLiteral("prop_mode_enumeration"), QStringLiteral(
        "shortname VARCHAR, name VARCHAR"));
}

bool DataBase::createTableSupportedContest()
{
    execQuery(Q_FUNC_INFO, "DROP TABLE IF EXISTS supportedcontests");
    return execQuery(Q_FUNC_INFO, "CREATE TABLE supportedcontests ("
                                  "id INTEGER PRIMARY KEY, "
                                  "longname VARCHAR, "
                                  "name VARCHAR)");
}

bool DataBase::createTableContest()
{
    //qDebug() << Q_FUNC_INFO << "  - Start";
    // qSqlQuery query;

    createTableSupportedContest();

    createTableWithId(QStringLiteral("contest"), QStringLiteral(
               "contest INTEGER NOT NULL, "
               "catoperator INTEGER NOT NULL, "
               "catassisted INTEGER NOT NULL, "
               "catpower INTEGER NOT NULL, "
               "catband INTEGER NOT NULL, "
               "catoverlay INTEGER NOT NULL, "
               "catmode INTEGER NOT NULL"));

    const QStringList catTables = { "contestcatoperator", "contestcatassisted", "contestcatpower",
                                    "contestcatband", "contestcatoverlay", "contestcatmode" };
    for (const QString &t : catTables)
    {
        execQuery(Q_FUNC_INFO, QStringLiteral("DROP TABLE IF EXISTS %1").arg(t));
        execQuery(Q_FUNC_INFO, QStringLiteral("CREATE TABLE %1 (id INTEGER PRIMARY KEY, name VARCHAR)").arg(t));
    }

    populateTableSupportedContest();

    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatoperator (id, name) VALUES ('0', 'N/A')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatoperator (id, name) VALUES ('1', 'Single-Operator')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatoperator (id, name) VALUES ('2', 'Multi-One')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatoperator (id, name) VALUES ('3', 'Multi-Two')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatoperator (id, name) VALUES ('4', 'Multi-Unlimited')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatoperator (id, name) VALUES ('5', 'CheckLog')");

    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatassisted (id, name) VALUES ('0', 'N/A')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatassisted (id, name) VALUES ('1', 'Non-Assisted')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatassisted (id, name) VALUES ('2', 'Assisted')");

    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatpower (id, name) VALUES ('0', 'N/A')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatpower (id, name) VALUES ('1', 'High-Power')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatpower (id, name) VALUES ('2', 'Low-Power')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatpower (id, name) VALUES ('3', 'QRP')");

    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatband (id, name) VALUES ('0', 'N/A')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatband (id, name) VALUES ('1', 'All-Band')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatband (id, name) VALUES ('2', 'Single-Band')");

    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatoverlay (id, name) VALUES ('0', 'N/A')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatoverlay (id, name) VALUES ('1', 'Classic')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatoverlay (id, name) VALUES ('2', 'Rookie')");

    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatmode (id, name) VALUES ('0', 'N/A')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatmode (id, name) VALUES ('1', 'SSB')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatmode (id, name) VALUES ('2', 'CW')");
    execQuery(Q_FUNC_INFO, "INSERT INTO contestcatmode (id, name) VALUES ('3', 'MIXED')");

    //qDebug() << Q_FUNC_INFO << "  - END";
    return true;
}

bool DataBase::populateTableSupportedContest()
{
    //qDebug() << Q_FUNC_INFO << "  - Start";
    // ADDING ALL THE CATEGORIES OPTIONS
    return execQuery(Q_FUNC_INFO, "INSERT INTO supportedcontests (id, longname, name) VALUES ('0', 'Normal log', 'DX')");
}

bool DataBase::createTableQSL_Via_enumeration()
{
    return createTableWithId(QStringLiteral("qsl_via_enumeration"), QStringLiteral(
        "shortname VARCHAR NOT NULL, name VARCHAR NOT NULL"));
}

bool DataBase::populateTableQSL_Via_enumeration()
{
    execQuery(Q_FUNC_INFO, "INSERT INTO qsl_via_enumeration (shortname, name) VALUES ('B', 'Bureau')");
    execQuery(Q_FUNC_INFO, "INSERT INTO qsl_via_enumeration (shortname, name) VALUES ('D', 'Direct')");
    execQuery(Q_FUNC_INFO, "INSERT INTO qsl_via_enumeration (shortname, name) VALUES ('E', 'Electronic')");
    execQuery(Q_FUNC_INFO, "INSERT INTO qsl_via_enumeration (shortname, name) VALUES ('M', 'Manager')");
    return true;
}


bool DataBase::createTableMode()
{
    return createTableWithId(QStringLiteral("mode"), QStringLiteral(
        "cabrillo VARCHAR NOT NULL, "
        "name VARCHAR NOT NULL, "
        "submode VARCHAR NOT NULL, "
        "deprecated VARCHAR NOT NULL, "
        "UNIQUE (name, submode)"));
}

bool DataBase::populateTableWithModes(const QStringList& submodes, const QString& mode, const QString& cabrillo)
{
    QStringList uniqueSubmodes;
    if (submodes.isEmpty()) {
        uniqueSubmodes << mode; // No submodes: the mode is its own submode
    } else {
        uniqueSubmodes = submodes;
        if (!uniqueSubmodes.contains(mode)) {
            uniqueSubmodes.prepend(mode);
        }
        uniqueSubmodes.removeDuplicates();
    }

    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT INTO mode (submode, name, cabrillo, deprecated) VALUES (:submode, :name, :cabrillo, '0')"));

    for (const QString& sm : std::as_const(uniqueSubmodes)) {
        QString finalSubmode = sm.trimmed().isEmpty() ? mode : sm;

        query.bindValue(":submode", finalSubmode);
        query.bindValue(":name", mode);
        query.bindValue(":cabrillo", cabrillo);

        if (!query.exec()) {
            queryErrorManagement(Q_FUNC_INFO, query.lastError().databaseText(), query.lastError().text(), query.lastQuery());
            return false;
        }
    }
    return true;
}

bool DataBase::populateTableMode()
{
    logEvent(Q_FUNC_INFO, "Start", Devel);
    Adif adif(Q_FUNC_INFO);
    bool ok = true;
    for (const AdifMode &m : adif.getModeList())
        if (!populateTableWithModes(m.submodes, m.mode, m.cabrillo))
            ok = false;
    return ok;
}

bool DataBase::createTableSatellites()
{
    /*
     *  uplink/downlink format is the following:
     *      Single frecuency: 145.950
     *      Segment: 145.950-145.975
     *      Several freqs: 145.950,435.950
     *      Several segments: 145.950-145.975,435.950-435.975
     *
     *  satmode format:
     *      Single mode: FM
     *      Modes complex Up/Downlink: USB/LSB
     *      Several modes (one per uplink/downlink pair): FM,SSB
     *      Several complex modes (one per uplink/downlink pair): USB/LSB,LSB/USB,FM
     */
    return createTableWithId(QStringLiteral("satellites"), QStringLiteral(
        "satarrlid VARCHAR, "
        "satname VARCHAR, "
        "uplink VARCHAR, "
        "downlink VARCHAR, "
        "satmode VARCHAR, "
        "UNIQUE (satarrlid)"));
}

bool DataBase::populateTableSatellites()
{
    // Data must come from:
    // https://lotw.arrl.org/lotw-help/frequently-asked-questions/#sats
    //qDebug() << Q_FUNC_INFO << " - Start";

    // qSqlQuery query;
    const QString tableName = QStringLiteral("satellites");

    // The satmode column has the following format: {Up/down-mode;Up/down-mode}
    // this way we can implement several freqs/modes per sat
    // Initially I will implement Up/Down only but KLog should be prepared to work with "-mode" also
    // being mode "SSB, CW, ... and other ADIF modes
    //To add a band, just create another line:


    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-10', 'AMSAT-OSCAR 10', '435.030,146.180', '145.81', 'SSB,CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-13', 'AMSAT-OSCAR 13', '435.423-435.573', '145.975-145.825', 'SSB,CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-16', 'AMSAT-OSCAR 16', '145.92', '437.026', 'FM/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-21', 'OSCAR 21/RS-14', '', '145.8', 'CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-24', 'Arsene-OSCAR 24', '', '145.975', 'PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-27', 'AMRAD-OSCAR 27', '145.85', '436.795', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-3', 'AMSAT-OSCAR 3', '145.975-146.025', '144.325-144.375', 'SSB,CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-4', 'AMSAT-OSCAR 4', '432.145-432.155', '144.300-144.310', 'SSB,CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-40', 'AMSAT-OSCAR 40','145.840-145.990,435.790-435.520', '2401.2225-2401.475', 'SSB,CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-51', 'AMSAT-OSCAR 51', '145.92', '435.3', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-6', 'AMSAT-OSCAR 6', '145.900-146.000', '29.450-29.550', 'SSB,CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-7', 'AMSAT-OSCAR 7', '145.850-145.950,432.180-432.120', '29.400-29.500,145.920-145.980', 'USB,LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-73', 'AMSAT-OSCAR 73', '435.150-435.130', '145.950-145.970', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-8', 'AMSAT-OSCAR 8', '145.850-145.900,145.900-146.000', '29.400-29.500,435.200-435.100', 'SSB,CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-85', 'AMSAT-OSCAR 85 (Fox-1A)', '435.170', '145.980', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('ARISS', 'ARISS', '145.200,144.490', '145.800,145.800', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('BIRD-BT', 'BHUTAN-1', '145.825', ',145.825', 'PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('BIRD-MY', 'UiTMSat-1', '145.825', ',145.825', 'PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('BIRD-PH', 'MAYA-1', '145.825', ',145.825', 'PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('BY70-1', 'Bayi Kepu Weixing 1', '145.92', '436.2', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('CAS-3H', 'LilacSat 2', '144.350,144.390', '437.225,144.390', 'FM,PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('CAS-4A', 'CAMSAT 4A', '435.210-435.230', '145.880-145.860', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('CAS-4B', 'CAMSAT 4B', '435.270-435.290', '145.935-145.915', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('DO-64', 'Delfi OSCAR-64', '', '145.870', 'CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('EO-79', 'FUNcube-3', '435.047-435.077', '145.935-145.965', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('EO-88', 'Emirates OSCAR 88 (Nayif-1)', '435.045-435.015', '145.960-145.990', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('FO-12', 'Fuji-OSCAR 12', '145.900-146.000,145.85', '435.900-435.800,435.91', 'SSB,PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('FO-20', 'Fuji-OSCAR 20', '145.900-146.000', '435.900-435.800', 'SSB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('FO-29', 'Fuji-OSCAR 29', '145.900-145.999', '435.900-435.800', 'LSB/USB,CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('HO-68', 'Hope OSCAR 68', '145.925-145.975,145.825', '435.765-435.715,435.675', 'LSB/USB,FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('IO-86', 'Indonesia OSCAR 86 (LAPAN-ORARI)', '435.880', '145.880', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('LO-19', 'Lusat-OSCAR 19', '145.840-145.900', '437.125-437.150', 'CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('LO-78', 'LituanicaSAT-1', '145.95,145.85', '435.1755,437.543', 'FM,PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('LO-87', 'LUSEX-OSCAR 87', '435.935-435.965', '145.935-145.965', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('MIREX', 'Mir packet digipeater', '145.985', '145.985', 'PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('NO-44', 'Navy-OSCAR 44', '145.827', '145.827', 'PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('NO-83', 'BRICsat','145.825,28.120', '145.825,435.975','PKT,PSK31')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('NO-84', 'PSAT', '145.825,28.120', '435.350', 'PKT,PSK31')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('RS-1',  'Radio Sputnik 1', '145', '29', '')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('RS-10', 'Radio Sputnik 10', '','29.357,29.403', '')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('RS-11', 'Radio Sputnik 11', '','29.357,29.403', '')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('RS-12', 'Radio Sputnik 12', '21.210-21.250', '29.410-29.450', 'SSB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('RS-13', 'Radio Sputnik 13', '21.260-21.300', '145.860-145.900', 'SSB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('RS-15', 'Radio Sputnik 15', '', '29.3525-29.3987', '')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('RS-2',  'Radio Sputnik 2', '145', '29', '')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('RS-44', 'DOSAAF-85', '145.935-145.995', '435.610-435.670', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, satmode) VALUES ('RS-5', 'Radio Sputnik 5', 'CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, satmode) VALUES ('RS-6', 'Radio Sputnik 6', '')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, satmode) VALUES ('RS-7', 'Radio Sputnik 7', 'CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, satmode) VALUES ('RS-8', 'Radio Sputnik 8', '')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('SAREX', 'Shuttle Amateur Radio Experiment packet digipeater', '144.80,144.49', '144.55', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('SO-35', 'Sunsat-OSCAR 35', '436.291', '145.825', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('SO-41', 'Saudi-OSCAR 41', '145.850', '436.775', 'CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('SO-50', 'Saudi-OSCAR 50', '145.850', '436.795', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('SO-67', 'Sumbandila OSCAR 67', '145.875', '435.345', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('UKUBE1', 'UKube-1 (FUNcube-2)', '435.080-435.060', '145.930-145.950,2401.0', 'LSB/USB,CW')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('UO-14', 'UOSAT-OSCAR 14', '145.975', '435.07', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('VO-52', 'VUsat-OSCAR 52', '435.220-435.280,435.225-435.275', '145.930-145.870,145.925-145.875', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('XW-2A', 'Hope 2A (CAS-3A)', '435.030-435.050', '145.665-145.685', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('XW-2B', 'Hope 2B (CAS-3B)', '435.090-435.110', '145.730-145.750', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('XW-2C', 'Hope 2C (CAS-3C)', '435.150-435.170', '145.795-145.815', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('XW-2D', 'Hope 2D (CAS-3D)', '435.210-435.230', '145.860-145.880', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('XW-2E', 'Hope 2E (CAS-3E)', '435.270-435.290', '145.915-145.935', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('XW-2F', 'Hope 2F (CAS-3F)', '435.330-435.350', '145.980-145.999', 'LSB/USB')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('LO-90', 'LilacSat-OSCAR 90 (LilacSat-1)', '145.985', '436.510', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-91', 'RadFxSat (Fox-1B)', '435.250', '145.960', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('AO-92', 'Fox-1D', '435.350,1267.35', '145.880', 'FM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('FS-3', 'FalconSat-3', '435.103', '145.840', 'PKT')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (satarrlid, satname, uplink, downlink, satmode) VALUES ('QO-100', 'Es''hail-2', '2400.050-2409.500', '10489.550-10499.000', 'SSB,CW')").arg(tableName));

     //qDebug() << Q_FUNC_INFO << " - END";
    return true;
}

bool DataBase::createTableEntity()
{
    if (!createTableWithId(QStringLiteral("entity"), QStringLiteral(
        "name VARCHAR NOT NULL, "
        "cqz INTEGER NOT NULL, "
        "ituz INTEGER NOT NULL, "
        "continent INTEGER NOT NULL, "
        "latitude DOUBLE NOT NULL, "
        "longitude DOUBLE NOT NULL, "
        "utc DOUBLE NOT NULL, "
        "dxcc INTEGER NOT NULL, "
        "mainprefix VARCHAR NOT NULL, "
        "deleted INTEGER, "
        "sincedate VARCHAR, "
        "todate VARCHAR, "
        "isoname VARCHAR, "
        "UNIQUE (dxcc, mainprefix)")))
    {
        return false;
    }

    const QStringList indexQueries = {
        QStringLiteral("CREATE INDEX idx_entity_mainprefix ON entity (mainprefix)"),
        QStringLiteral("CREATE INDEX idx_entity_cqz ON entity (cqz)"),
        QStringLiteral("CREATE INDEX idx_entity_ituz ON entity (ituz)"),
        QStringLiteral("CREATE INDEX idx_entity_continent ON entity (continent)")
    };
    for (const QString &indexQuery : indexQueries)
    {
        if (!execQuery(Q_FUNC_INFO, indexQuery))
            return false;
    }
    return true;
}

bool DataBase::createTableBand()
{
    return createTableWithId(QStringLiteral("band"), QStringLiteral(
        "lower DOUBLE NOT NULL, "
        "upper DOUBLE NOT NULL, "
        "cabrillo VARCHAR NOT NULL, "
        "name VARCHAR NOT NULL, "
        "UNIQUE (lower, upper, cabrillo, name)"));
}

bool DataBase::populateTableBand()
{
    // Cabrillo definition: http://wwrof.org/cabrillo/cabrillo-specification-v3/

    //qDebug() << Q_FUNC_INFO << " - Start";


    const QString tableName = QStringLiteral("band");


    //To add a band, just create another line:
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('0', '0', '0', 'Light')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('SUBMM', '300000', '7500000', 'SUBMM')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('1mm', '241000', '250000', '241G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('2mm', '142000', '149000', '142G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('2.5mm', '119980', '120020', '119G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('4mm', '75500', '81000', '75G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('6mm', '47000', '47200', '47G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('1.25CM', '24000', '24250', '24G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('3CM', '10000', '10500', '10G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('6CM', '5650', '5925', '5.7G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('9CM', '3300', '3500', '3.4G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('13CM', '2340', '2450', '2.3G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('23CM', '1240', '1300', '1.2G')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('33CM', '902', '928', '902')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('70CM', '420', '450', '432')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('1.25M', '222', '225', '222')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('2M', '144', '148', '144')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('4M', '70', '71', '70')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('5M', '54.000001', '69.9', '5M')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('6M', '50', '54', '50')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('8M', '40', '45', '40')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('10M', '28.0', '29.7', '28000')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('12M', '24.89', '24.99', '24900')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('15M', '21.0', '21.45', '21000')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('17M', '18.068', '18.168', '18100')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('20M', '14.0', '14.35', '14000')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('30M', '10.0', '10.15', '10000')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('40M', '7.0', '7.3', '7000')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('60M', '5.102', '5.404', '60M')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('80M', '3.5', '4.0', '3500')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('160M', '1.8', '2.0', '1800')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('560M', '0.501', '0.504', '560M')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('630M', '0.472', '0.479', '630M')").arg(tableName));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO %1 (name, lower, upper, cabrillo) VALUES ('2190M', '0.1357', '0.1378', '2190M')").arg(tableName));

    //updateBandHash();

    //qDebug() << Q_FUNC_INFO << " - END";
    return true;
}


bool DataBase::populatePropagationModes()
{
    //qDebug() << Q_FUNC_INFO << " - Start";
    // qSqlQuery query;

    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('AS', 'Aircraft Scatter')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('AUR', 'Aurora')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('AUE', 'Aurora-E')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('BS', 'Back scatter')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('ECH', 'EchoLink')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('EME', 'Earth-Moon-Earth')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('ES', 'Sporadic E')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('FAI', 'Field Aligned Irregularities')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('F2', 'F2 Reflection')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('GWAVE', 'Ground Wave')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('INTERNET', 'Internet-assisted')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('ION', 'Ionoscatter')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('IRL', 'IRLP')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('LOS', 'Line of Sight')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('MS', 'Meteor scatter')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('RPT', 'Terrestrial or atmospheric repeater or transponder')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('RS', 'Rain scatter')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('SAT', 'Satellite')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('TEP', 'Trans-equatorial')"));
    execQuery(Q_FUNC_INFO, QString("INSERT INTO prop_mode_enumeration (shortname, name) VALUES ('TR', 'Tropospheric ducting')"));

    //qDebug() << Q_FUNC_INFO << "  - END";
    return true;
}


bool DataBase::populateContestData()
{
    //qDebug() << Q_FUNC_INFO << " - Start";



    // CONTEST DEFINITIONS START HERE

    // DX
    execQuery(Q_FUNC_INFO, "INSERT INTO contest (contest, catoperator, catassisted, catpower, catband, catoverlay, catmode) VALUES (0, 0, 0, 0, 0, 0, 0)");

    // DX START
/*
    // CQ WW DX SSB START
    execQuery(Q_FUNC_INFO, "INSERT INTO contest (contest, catoperator, catassisted, catpower, catband, catoverlay, catmode) VALUES (1, 1, 1, 1, 1, 0, 1)");
    // CQ WW DX SSB END
*/

    //qDebug() << Q_FUNC_INFO << "  - END";
    return true;
}

bool DataBase::createAndPopulateAwardEnumeration()
{
    if (!createTableWithId(QStringLiteral("award_enumeration"), QStringLiteral("name VARCHAR NOT NULL")))
    {
            return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO award_enumeration (name) VALUES ('AJA')"))
    {
            return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO award_enumeration (name) VALUES ('CQDX')"))
    {
            return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO award_enumeration (name) VALUES ('CQDXFIELD')"))
    {
            return false;
    }
    return execQuery(Q_FUNC_INFO, "INSERT INTO award_enumeration (name) VALUES ('DXCC')");
}

bool DataBase::createAndPopulateARRLSectEnumeration()
{
    if (!createTableWithId(QStringLiteral("arrl_sect_enumeration"), QStringLiteral("shortname VARCHAR NOT NULL, name VARCHAR NOT NULL")))
        return false;
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO arrl_sect_enumeration (shortname, name) VALUES ('AL', 'Alabama')"))
        return false;

    /*
    execQuery(");
    execQuery(Q_FUNC_INFO, "INSERT INTO arrl_sect_enumeration (shortname, name) VALUES ('AB', 'Alberta')");
    execQuery(Q_FUNC_INFO, "INSERT INTO arrl_sect_enumeration (shortname, name) VALUES ('AR', 'Arkansas')");
    execQuery(Q_FUNC_INFO, "INSERT INTO arrl_sect_enumeration (shortname, name) VALUES ('AZ', 'Arizona')");
    execQuery(Q_FUNC_INFO, "INSERT INTO arrl_sect_enumeration (shortname, name) VALUES ('BC', 'British Columbia')");
    execQuery(Q_FUNC_INFO, "INSERT INTO arrl_sect_enumeration (shortname, name) VALUES ('CO', 'Colorado')");
    */

    //The following must be the last one
    return execQuery(Q_FUNC_INFO, "INSERT INTO arrl_sect_enumeration (shortname, name) VALUES ('AK', 'Alaska')");
        return false;
}


bool DataBase::createAndPopulateAnt_path_enumeration()
{
    if (!createTableWithId(QStringLiteral("ant_path_enumeration"), QStringLiteral("shortname VARCHAR NOT NULL, name VARCHAR NOT NULL")))
    {
        return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO ant_path_enumeration (shortname, name) VALUES ('G', 'GrayLine')"))
    {
        return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO ant_path_enumeration (shortname, name) VALUES ('O', 'Other')"))
    {
        return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO ant_path_enumeration (shortname, name) VALUES ('S', 'ShortPath')"))
    {
        return false;
    }
    return execQuery(Q_FUNC_INFO, "INSERT INTO ant_path_enumeration (shortname, name) VALUES ('L', 'LongPath')");
}

bool DataBase::createAndPopulateContinents()
{
    //qDebug() << Q_FUNC_INFO ;
    if (!createTableWithId(QStringLiteral("continent"), QStringLiteral("shortname VARCHAR NOT NULL, name VARCHAR NOT NULL")))
    {
        return false;
    }

    if (!execQuery(Q_FUNC_INFO, "INSERT INTO continent (shortname, name) VALUES ('AF', 'Africa')"))
    {
        return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO continent (shortname, name) VALUES ('AS', 'Asia')"))
    {
        return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO continent (shortname, name) VALUES ('EU', 'Europe')"))
    {
        return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO continent (shortname, name) VALUES ('NA', 'North America')"))
    {
        return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO continent (shortname, name) VALUES ('OC', 'Oceania')"))
    {
        return false;
    }
    if (!execQuery(Q_FUNC_INFO, "INSERT INTO continent (shortname, name) VALUES ('SA', 'South America')"))
    {
        return false;
    }
    return execQuery(Q_FUNC_INFO, "INSERT INTO continent (shortname, name) VALUES ('AN', 'Antartica')");
}


bool DataBase::updateDBVersion(QString _softV, QString _dbV)
{
    QString dateString = util->getDateDBStringFromDate(QDate::currentDate());
    //qDebug() << Q_FUNC_INFO << " - Start (date/SoftVersion/dbVersion): " << dateString << "/" << _softV << "/" << _dbV ;
    // qString stringQuery = "INSERT INTO softwarecontrol (dateupgrade, softversion, dbversion) VALUES ('" + dateString + "', '" + _softV + "', '" + _dbV + "')";


    QSqlQuery query;
    query.prepare("INSERT INTO softwarecontrol (dateupgrade, softversion, dbversion) VALUES (:date, :soft, :db)");
    query.bindValue(":date", dateString);
    query.bindValue(":soft", _softV);
    query.bindValue(":db", _dbV);
    return query.exec();

    //return execQuery(Q_FUNC_INFO, stringQuery);
}


QMultiMap<QString, int> DataBase::fillCountryCodes()
{
    //qDebug() << Q_FUNC_INFO;
    QMultiMap<QString, int> countryCodes;
    countryCodes.clear ();
    countryCodes.insert ("mt", 246);
    countryCodes.insert ("un", 247);
    countryCodes.insert ("mc", 260);
    countryCodes.insert ("mu", 4);
    countryCodes.insert ("mu", 165);
    countryCodes.insert ("mu", 207);
    countryCodes.insert ("gq", 49);
    countryCodes.insert ("gq", 195);
    countryCodes.insert ("fj", 176);
    countryCodes.insert ("fj", 489);
    countryCodes.insert ("fj", 460);
    countryCodes.insert ("sz", 468);
    countryCodes.insert ("tn", 474);
    countryCodes.insert ("vn", 293);
    countryCodes.insert ("gn", 107);
    countryCodes.insert ("bv", 24);
    countryCodes.insert ("no", 199);
    countryCodes.insert ("az", 18);
    countryCodes.insert ("ge", 75);
    countryCodes.insert ("me", 514);
    countryCodes.insert ("lk", 315);
    countryCodes.insert ("ch", 177);  // ITU HQ
    countryCodes.insert ("us", 289);  // UN HQ
    countryCodes.insert ("tl", 511);  // Timor Leste
    countryCodes.insert ("il", 336);  // Israel
    countryCodes.insert ("ly", 436);  // Libya
    countryCodes.insert ("cy", 215);  // Cyprus
    countryCodes.insert ("tz", 470);  // Tanzania
    countryCodes.insert ("ng", 450);  // Nigeria
    countryCodes.insert ("mg", 438);  // Madagascar
    countryCodes.insert ("mr", 444);  // Mauritania
    countryCodes.insert ("ne", 187);  // Niger
    countryCodes.insert ("tg", 483);  // Togo
    countryCodes.insert ("ws", 190);  // Samoa
    countryCodes.insert ("ug", 286);  // Uganda
    countryCodes.insert ("ke", 430);  // Kenya
    countryCodes.insert ("sn", 456);  // Senegal
    countryCodes.insert ("jm", 82);   // Jamaica
    countryCodes.insert ("es", 281);  // Spain
    countryCodes.insert ("ls", 432);  // Lesotho
    countryCodes.insert ("mw", 440);  // Malawi
    countryCodes.insert ("dz", 400);  // Algeria
    countryCodes.insert ("ye", 492);  // Yemen
    countryCodes.insert ("bb", 62);   // Barbados
    countryCodes.insert ("mv", 159);  // Maldives
    countryCodes.insert ("gy", 129);  // Guyana
    countryCodes.insert ("hr", 497);  // Croatia
    countryCodes.insert ("gh", 424);  // Ghana
    countryCodes.insert ("mt", 257);  // Malta
    countryCodes.insert ("zm", 482);  // Zambia
    countryCodes.insert ("kw", 348);  // Kuwait
    countryCodes.insert ("sl", 458);  //Sierra Leone
    countryCodes.insert ("my", 299);  // West Malaysia
    countryCodes.insert ("my", 46);   // East Malaysia
    countryCodes.insert ("np", 369);  // Nepal
    countryCodes.insert ("cd", 414);  // Dem Rep Congo
    countryCodes.insert ("bi", 404);  // Burundi
    countryCodes.insert ("sg", 381);  // Singapore
    countryCodes.insert ("rw", 454);  // Rwanda
    countryCodes.insert ("tt", 90);   // Trinidad & Tobago
    countryCodes.insert ("bw", 402);
    countryCodes.insert ("to", 160);
    countryCodes.insert ("om", 370);
    countryCodes.insert ("bt", 306);  // Bhutan
    countryCodes.insert ("ae", 391);  // Un Arab Emirates
    countryCodes.insert ("qa", 376);  // Qatar
    countryCodes.insert ("bh", 304);  // Bahrain
    countryCodes.insert ("pk", 372);  // Pakistan
    countryCodes.insert ("tw", 386);  // Taiwan
    countryCodes.insert ("tw", 505);  // Pratas Is
    countryCodes.insert ("cn", 318);  // China
    countryCodes.insert ("nr", 157);  //  Nauru
    countryCodes.insert ("ad", 203);  // Andorra
    countryCodes.insert ("gm", 422);  // Gambia
    countryCodes.insert ("bs", 60);
    countryCodes.insert ("mz", 181);  // Mozambique
    countryCodes.insert ("cl", 112);  // Chile
    countryCodes.insert ("cl", 217);  // San Felix
    countryCodes.insert ("cl", 47);   // Easter Is
    countryCodes.insert ("cl", 125);  //  Juan Fernandez is
    countryCodes.insert ("cu", 70);   // Cuba
    countryCodes.insert ("ma", 446);  // Morocco
    countryCodes.insert ("bo", 104);  // Bolivia
    countryCodes.insert ("pt", 272);  // Portugal
    countryCodes.insert ("pt", 256);  // Madeira
    countryCodes.insert ("pt", 149);  // Azores
    countryCodes.insert ("uy", 144);  // Uruguay
    countryCodes.insert ("ca", 211);  // Sable Is
    countryCodes.insert ("ca", 252);  // St Paul is
    countryCodes.insert ("ao", 401);  // Angola
    countryCodes.insert ("cv", 409);  // Cape Verde
    countryCodes.insert ("km", 411);  // Comoros
    countryCodes.insert ("de", 230);  // Fed Rep Germany
    countryCodes.insert ("ph", 375);  //Philippines
    countryCodes.insert ("er", 51);   // Eritrea
    countryCodes.insert ("ps", 510);  // Palestine
    countryCodes.insert ("ck", 191);  // North Cook
    countryCodes.insert ("ck", 234);  // South Cook
    countryCodes.insert ("nu", 188);  // Niue
    countryCodes.insert ("ba", 501);  // Bosnia
    countryCodes.insert ("balear", 21); // Balearic is
    countryCodes.insert ("canary", 29); // Canary Is
    countryCodes.insert ("ceuta", 32);  // Ceuta & Melilla //TODO: Fix the flag
    countryCodes.insert ("ie", 245); // Ireland
    countryCodes.insert ("am", 14);
    countryCodes.insert ("lr", 434);
    countryCodes.insert ("ir", 330);  // Iran
    countryCodes.insert ("mv", 179); // Moldova
    countryCodes.insert ("ee", 52);  //  Estonia
    countryCodes.insert ("et", 53);  // Ethiopia
    countryCodes.insert ("by", 27);  // Belarus
    countryCodes.insert ("kg", 135); // Kyrgyzstan
    countryCodes.insert ("tm", 280); // Turkmenistan
    countryCodes.insert ("tj", 262); // Tajikistan
    countryCodes.insert ("fr", 227); // France
    countryCodes.insert ("fr", 79);  // Guadeloupe
    countryCodes.insert ("yt", 169); // Mayotte
    countryCodes.insert ("fr", 516); // St Barthelemy
    countryCodes.insert ("fr", 36);  // Clipperton Is
    countryCodes.insert ("nc", 162);  // New Caledonia
    countryCodes.insert ("nc", 512);  // Chesterfield Is
    countryCodes.insert ("mq", 84);   // Martinique
    countryCodes.insert ("pf", 175);  // French Polynesia
    countryCodes.insert ("pf", 508);  // Austral Is
    countryCodes.insert ("pm", 277);  //  St Pierre & Miquelon
    countryCodes.insert ("re", 453);  //Reunion Is
    countryCodes.insert ("fr", 213); // St Marteen
    countryCodes.insert ("fr", 99);  // Glorioso is
    countryCodes.insert ("fr", 124); // Juan de nova, Europa
    countryCodes.insert ("fr", 276);  //  Tromelin - TODO: Add the wikipedia flag
    countryCodes.insert ("fr", 41);  // Crozet
    countryCodes.insert ("fr", 131);  // Kerguelen
    //TODO: Add the wikipedia flag http://es.wikipedia.org/wiki/Tierras_Australes_y_Ant%C3%A1rticas_Francesas
    countryCodes.insert ("fr", 10);  //Amsterdam & St Paul is
    //TODO: Add the wikipedia flag
    countryCodes.insert ("wf", 298);  // Wallis & Futuna is
    countryCodes.insert ("gf", 63);  // French Guiana
    //TODO: Add the wikipedia flag
    countryCodes.insert ("england", 223);  // England
    countryCodes.insert ("gb", 114); //Isle of Man
    //TODO: Add the wikipedia flag
    countryCodes.insert ("northernireland", 265); // Northern Ireland
    countryCodes.insert ("gb", 122);  // Jersey
    countryCodes.insert ("scotland", 279);  //  Scotland
    countryCodes.insert ("scotland", 1279);  //  Shetland is (Scotland)
    countryCodes.insert ("gb", 106);  // Guernsey
    //TODO: Add the wikipedia flag
    countryCodes.insert ("wales", 294);  // Wales
    countryCodes.insert ("sb", 185); // Solomon
    countryCodes.insert ("sb", 507);  // Temotu Province
    countryCodes.insert ("hu", 239);  // Hungary
    countryCodes.insert ("ch", 287);  // Switzerland
    countryCodes.insert ("li", 251); // Liechtenstein
    countryCodes.insert ("ec", 120);  // Ecuador
    countryCodes.insert ("ec", 71);  // Galapagos Is
    countryCodes.insert ("ht", 78);  // Haiti
    countryCodes.insert ("do", 72);  // Dominican Rep
    countryCodes.insert ("co", 116);  // Colombia
    countryCodes.insert ("co", 216);  // San Andres & Providencia
    countryCodes.insert ("co", 161);  // Malpelo
    countryCodes.insert ("kr", 137);  // Rep Korea
    countryCodes.insert ("pa", 88);  // Panama
    countryCodes.insert ("hn", 80); // Honduras
    countryCodes.insert ("th", 387);  // Thailand
    countryCodes.insert ("va", 295);
    countryCodes.insert ("sa", 378); // Saudi Arabia
    countryCodes.insert ("it", 248);  // Italy
    countryCodes.insert ("it", 1248);  // African Italy
    countryCodes.insert ("it", 2248); // Sicily
    countryCodes.insert ("it", 225);  // Sardinia
    countryCodes.insert ("dj", 382);  // Djibouti
    countryCodes.insert ("gd", 77);  // Grenada
    countryCodes.insert ("gw", 109);  // Guinea-Bissau
    countryCodes.insert ("lc", 97);  // St Lucia
    countryCodes.insert ("dm", 95);  // Dominica
    countryCodes.insert ("vc", 98);  // St Vicent
    countryCodes.insert ("jp", 339);  // Japan
    countryCodes.insert ("jp", 177);  // Minami Torishima
    countryCodes.insert ("jp", 192);  // Ogasawara
    countryCodes.insert ("mn", 363);  // Mongolia
    countryCodes.insert ("sj", 259);  // Svalbard
    countryCodes.insert ("sj", 1259);  // Svalbard
    countryCodes.insert ("sj", 118);  // Jan Mayen
    countryCodes.insert ("jo", 342);
    countryCodes.insert ("us", 291);
    countryCodes.insert ("us", 105);
    countryCodes.insert ("mp", 166);
    countryCodes.insert ("us", 20);
    countryCodes.insert ("gu", 103);
    countryCodes.insert ("us", 123);
    countryCodes.insert ("us", 174);
    countryCodes.insert ("us", 197);
    countryCodes.insert ("us", 134);
    countryCodes.insert ("us", 110);  // Hawaii
    //TODO: Add the wikipedia flag
    countryCodes.insert ("us", 138);  // Kure is
    countryCodes.insert ("as", 9);  // American Samoa
    countryCodes.insert ("as", 515);  // Swains is
    countryCodes.insert ("us", 297);  // Wake is
    countryCodes.insert ("us", 6); // Alaska
    countryCodes.insert ("us", 182);  // Navassa Is
    countryCodes.insert ("vi", 285);  // Us Virgin is
    countryCodes.insert ("pr", 202);  // Puerto Rico
    countryCodes.insert ("us", 43);  // Desecheo Is
    countryCodes.insert ("no", 266);  // Norway
    countryCodes.insert ("ar", 100);  // Argentina
    countryCodes.insert ("lu", 254);  // Luxembourg
    countryCodes.insert ("lt", 146);  // Lithuania
    countryCodes.insert ("bg", 212);  // Bulgaria
    countryCodes.insert ("pe", 136);  // Peru
    countryCodes.insert ("lb", 354);  // Lebanon
    countryCodes.insert ("at", 206);  // Austria & Viena Intl HQ
    countryCodes.insert ("fi", 224);  // Findland
    countryCodes.insert ("fi", 5); // Aland is
    countryCodes.insert ("fi", 167);  // Market Reef
    countryCodes.insert ("cz", 503);  // Czech Rep
    countryCodes.insert ("sk", 504);  // Slovak Rep
    countryCodes.insert ("be", 209);  // Belgium
    countryCodes.insert ("gl", 237);  // Greenland
    countryCodes.insert ("dk", 222); // Faroe is
    //TODO: Add the wikipedia flag
    countryCodes.insert ("dk", 221);  // Denmark
    countryCodes.insert ("pg", 163);  // Papua New Guinea
    countryCodes.insert ("aw", 91);  // Aruba
    countryCodes.insert ("kp", 344);  //Dpr Korea
    countryCodes.insert ("nl", 263); // Netherlands
    countryCodes.insert ("cw", 517);  // Curacao
    //TODO: Add the wikipedia flag
    countryCodes.insert ("bq", 520);  // Bonaire
    //TODO: Add the wikipedia flag
    countryCodes.insert ("nl", 519);  // Saba & St Eustatius
    //TODO: Add the wikipedia flag
    countryCodes.insert ("shm", 518);  // Sint Marteen
    //TODO: Add the wikipedia flag
    countryCodes.insert ("br", 108);  // Brazil
    countryCodes.insert ("br", 56);  // Fernando de Noronha
    countryCodes.insert ("br", 253);  //  St Peter & St Paul
    countryCodes.insert ("br", 273);  // Trindade & Martim Vaz
    countryCodes.insert ("sr", 140);  // Suriname
    countryCodes.insert ("ru", 61);  // Franz Josef Land
    countryCodes.insert ("eh", 302); // Western Sahara
    //TODO: Add the wikipedia flag
    countryCodes.insert ("bd", 305);  // Bangladesh
    countryCodes.insert ("si", 499);  // Slovenia
    countryCodes.insert ("sc", 379);  // Seychelles
    countryCodes.insert ("st", 219);  // Sao Tome & Principe
    countryCodes.insert ("se", 284);  // Sweden
    countryCodes.insert ("pl", 269);  // Poland
    countryCodes.insert ("sd", 466);  // Sudan
    countryCodes.insert ("eg", 478);  // Egypt
    countryCodes.insert ("gr", 236);  // Greece
    countryCodes.insert ("gr", 180);  // Mount Athos
    countryCodes.insert ("gr", 45);  // Dodecanese
    countryCodes.insert ("gr", 40);  // Crete
    countryCodes.insert ("tv", 282); // Tuvalu
    countryCodes.insert ("ki", 301); // Western Kiribati
    countryCodes.insert ("ki", 31);  // Central Kiribati
    countryCodes.insert ("ki", 48); // Eastern Kiribati
    countryCodes.insert ("ki", 490); // Banaba is
    countryCodes.insert ("so", 232);  // Somalia
    countryCodes.insert ("sm", 278); // San Marino
    countryCodes.insert ("pw", 22);  // Palau
    countryCodes.insert ("tr", 390);  // Turkey
    countryCodes.insert ("tr", 1390);  // European Turkey
    countryCodes.insert ("is", 242); // Iceland
    countryCodes.insert ("gt", 76); // Guatemala
    //TODO: Add the wikipedia flag
    countryCodes.insert ("cr", 308);  // Costa Rica
    countryCodes.insert ("cr", 37); // Coco is
    countryCodes.insert ("cm", 406);  // Cameroon
    countryCodes.insert ("fr", 214);  // Corsica
    // TODO: Add the wikipedia flag
    countryCodes.insert ("cf", 408);  // Central African Rep
    countryCodes.insert ("cg", 412);  // Rep of Congo
    countryCodes.insert ("ga", 420);  // Gabon
    countryCodes.insert ("td", 410);  // Chad
    countryCodes.insert ("ci", 428);  // Cote d'Ivoire
    countryCodes.insert ("bj", 416); // Benin
    countryCodes.insert ("ml", 442);  // Mali
    countryCodes.insert ("ru", 54); // European Russia
    countryCodes.insert ("ru", 15);  // Asiatic Russia
    countryCodes.insert ("ru", 126);  // Kaliningrad
    countryCodes.insert ("uz", 292);  // Uzbekistan
    countryCodes.insert ("kz", 130);  // Kazakhstan
    countryCodes.insert ("ua", 288);  // Ukraine
    countryCodes.insert ("ag", 94);  // Antigua & Barbuda
    countryCodes.insert ("bz", 66);  // Belize
    countryCodes.insert ("kn", 249);  // St Kitts & Nevis
    countryCodes.insert ("na", 464);  // Namibia
    countryCodes.insert ("fm", 173);  // Micronesia
    countryCodes.insert ("fm", 168);  // Marshall Is
    countryCodes.insert ("bn", 345); // Brunei Darusalam
    countryCodes.insert ("ca", 1);  // Canada
    countryCodes.insert ("au", 150);  // Australia
    countryCodes.insert ("hm", 111);  // Heard Is
    countryCodes.insert ("au", 153);  // Macquarie is
    countryCodes.insert ("cc", 38);  //  Cocos / Keeling is
    countryCodes.insert ("au", 147); //  Lord Howe is
    countryCodes.insert ("au", 171); // Mellish Reed
    countryCodes.insert ("nf", 189); // Norkfolk is
    countryCodes.insert ("au", 303);  // Willis Is
    countryCodes.insert ("cx", 35);  // Christmas is
    countryCodes.insert ("ai", 12); //  Anguilla
    countryCodes.insert ("ms", 96);  // Montserrat
    countryCodes.insert ("vg", 65);  // British is
    countryCodes.insert ("tc", 89);  // Turks & Caicos is
    countryCodes.insert ("pn", 172);  // Pitcairn
    countryCodes.insert ("gb", 513);  // Ducie is
    countryCodes.insert ("fk", 141);  // Falkland is
    countryCodes.insert ("gs", 235);  // South Georgia is
    countryCodes.insert ("southbritish", 241);  // South Shetland is
    countryCodes.insert ("un", 238);  // South Orkney is
    countryCodes.insert ("gs", 240);  // South Sandwich Is
    countryCodes.insert ("bm", 64);  // Bermuda
    countryCodes.insert ("io", 33);  // Chagos is
    countryCodes.insert ("hk", 321);  // Hong Kong
    countryCodes.insert ("in", 324);  // India
    countryCodes.insert ("in", 11);  // Andaman & Nicobar
    countryCodes.insert ("in", 142);  // Lakshadweep Is
    countryCodes.insert ("mx", 50);  // Mexico
    countryCodes.insert ("mx", 204);  // Revilagigedo
    countryCodes.insert ("bf", 480);  // Burkina Faso
    countryCodes.insert ("kh", 312); //  Cambodia
    countryCodes.insert ("la", 143);  // Laos
    countryCodes.insert ("mo", 152); // Macao
    countryCodes.insert ("mm", 309);  // Myanmar
    countryCodes.insert ("af", 3);  // Afganistan
    countryCodes.insert ("id", 327);  // Indonesia
    countryCodes.insert ("iq", 333);  // Iraq
    countryCodes.insert ("vu", 158);  // Vanuatu
    countryCodes.insert ("sy", 384); // Syria
    countryCodes.insert ("lv", 145);  // Latvia
    countryCodes.insert ("ni", 86);  //  Nicaragua
    countryCodes.insert ("ro", 275); // Romania
    countryCodes.insert ("sv", 74);  // El Salvador
    countryCodes.insert ("rs", 296); // Serbia
    countryCodes.insert ("ve", 148);  // Venezuela
    countryCodes.insert ("ve", 17); // Aves Is
    countryCodes.insert ("zw", 452);  // Zimbabwe
    countryCodes.insert ("mk", 502);  // Macedonia
    countryCodes.insert ("ss", 521);  //Rep South Sudan
    countryCodes.insert ("al", 7);  // Albania
    countryCodes.insert ("gi", 233);  // Gibraltar
    countryCodes.insert ("gb", 283);  // UK Base Aereas Cyprus
    countryCodes.insert ("sh", 250); // St Helena
    countryCodes.insert ("sh", 205);  // Ascension is
    countryCodes.insert ("sh", 274);  // Tristan da Cunha & Gough is
    countryCodes.insert ("ky", 69); // Cayman Is
    countryCodes.insert ("tk", 270);  // Tokelau Is
    countryCodes.insert ("marquesas", 509);  // Marquesas Is
    countryCodes.insert ("nz", 170);  // New Zeland
    countryCodes.insert ("nz", 34);  // Chatham Is
    countryCodes.insert ("nz", 133);  // Kermadec is
    countryCodes.insert ("nz", 16);  // Auckland & Campbell is
    countryCodes.insert ("py", 132);  // Paraguay
    countryCodes.insert ("za", 462);  // South Africa
    countryCodes.insert ("za", 201);  // Pr Edward & Marion Is
    countryCodes.insert ("xk", 522);  // Kosovo
    // Countries without flag or controversial - Data is added just to keep the DB filled-up
    countryCodes.insert ("un", 506);  // Scarboroug Reef
    countryCodes.insert ("un", 13); //  Antartica

    return countryCodes;
}

bool DataBase::updateTheEntityTableISONames()
{
    //qDebug() << Q_FUNC_INFO << " - Start";
    QSqlQuery query;
    QString sq;

    //First of all we will check if the entity table does contain data. We can't update something non existent!
    if (!hasTheTableData("entity"))
    {
       //qDebug() << Q_FUNC_INFO << " : Entity has NO data";
       // emit debugLog(Q_FUNC_INFO, "1", 7);
        return false;
    }
    QMultiMap<QString, int> countryCodes;
    countryCodes.clear ();

    countryCodes = fillCountryCodes ();

    foreach (const QString &str, countryCodes.uniqueKeys()) {
        foreach (int i, countryCodes.values(str))
        {
            if (!updateEntity (str, i))
            {
                //qDebug() << Q_FUNC_INFO << " : Update entity failed: " << str;
                return false;
            }
            //qDebug() << str << ':' << i;
        }
    }
    //qDebug() << Q_FUNC_INFO << "  - END";
    return true;
}

bool DataBase::updateEntity (const QString &_codeString, const int _code)
{
    //qDebug() << Q_FUNC_INFO << "ISOCode: " << _codeString << " - int: " << QString::number(_code);
    QString sq = QString ("UPDATE entity SET isoname='%1' WHERE dxcc='%2'").arg(_codeString).arg(_code);
    //TODO Capture and manage the error
    return execQuery(Q_FUNC_INFO, sq);
}

bool DataBase::doesEntityTablehaveData()
{
    QString sq = QString("SELECT COUNT(id) FROM entity");
    QSqlQuery query;
    if (!query.exec(sq))
        return false;
    else if(!query.next())
        return false;
    else if (!query.isValid())
        return false;

    return ((query.value(0)).toInt() > 0);
}

bool DataBase::hasTheTableData(const QString &_tableName)
{
    //qDebug() << Q_FUNC_INFO << ": " << _tableName ;
    QSqlQuery query;

    QString stringQuery = QString("SELECT count(id) FROM %1").arg(_tableName);
    if (!query.exec(stringQuery))
    {
        queryErrorManagement(Q_FUNC_INFO, query.lastError().databaseText(), query.lastError().text(), query.lastQuery());
        return false;
    }

    if (!query.next())
        return false;

    if (!query.isValid())
        return false;

    int _num = (query.value(0)).toInt();
    query.finish();
    return (_num > 0);
}

int DataBase::getNumberOfQsos(const int _logNumber)
{
    QString stringQuery = QString();
    if (_logNumber<1)
    {
        stringQuery = QString("SELECT COUNT (*) FROM log");
    }
    else
    {
        stringQuery = QString("SELECT COUNT (*) FROM log WHERE lognumber='%1'").arg(_logNumber);
    }
    QSqlQuery query;
    bool sqlOK = query.exec(stringQuery);
    int qsos = 0;

    if (sqlOK)
    {
        query.next();
        qsos = (query.value(0)).toInt();
    }
    else
    {
        queryErrorManagement(Q_FUNC_INFO, query.lastError().databaseText(), query.lastError().text(), query.lastQuery());
    }
    query.finish();
    return qsos;
}




bool DataBase::beginTransaction()
{
    if (db.driver()->hasFeature(QSqlDriver::Transactions))
        return db.transaction();
    return false;
}

bool DataBase::commitTransaction()
{
    if (db.driver()->hasFeature(QSqlDriver::Transactions))
        return db.commit();
    return false;
}

bool DataBase::rollbackTransaction()
{
    if (db.driver()->hasFeature(QSqlDriver::Transactions))
        return db.rollback();
    return false;
}

void DataBase::queryErrorManagement(const QString &_functionFailed, const QString &errorCodeS, const QString &_nativeError, const QString &_failedQuery)
{
    // Errors must not be silently discarded: at least they are shown in the console
    qWarning().noquote() << "KLog DB error in" << _functionFailed << "-" << _nativeError
                         << "(" << errorCodeS << ") - Query:" << _failedQuery;
    //qDebug() << Q_FUNC_INFO << ": constrid    : " << QString::number(constrid) ;
    //qDebug() << Q_FUNC_INFO << ": Function    : " << _functionFailed ;
    //qDebug() << Q_FUNC_INFO << ": Native      : " << _nativeError ;
    //qDebug() << Q_FUNC_INFO << ": Error       : " << _functionFailed << errorCodeS ;
    //qDebug() << Q_FUNC_INFO << ": Query failed: " << _failedQuery ;
}

 bool DataBase::execQuery(const QString &function, const QString &stringQuery)
 {
    //qDebug() << Q_FUNC_INFO << ": " << function << " : " << stringQuery ;
    QSqlQuery query;
    query.prepare(stringQuery);
    bool ok = query.exec(stringQuery);
    query.finish();
    if (!ok)
    {
        //qDebug() << Q_FUNC_INFO << ": NOK";
        queryErrorManagement(function, query.lastError().databaseText(), query.lastError().text(), query.lastQuery());
    }
    //qDebug() << Q_FUNC_INFO << ": OK";
    return ok;
 }

 void DataBase::logEvent(const QString &_func, const QString &_msg, DebugLogLevel _level)
 {
     //qDebug() << _func << ": log: " << _msg;
    if (logLevel<=_level)
        emit debugLog (_func, _msg, _level);
 }

 void DataBase::setLogLevel(const DebugLogLevel _b)
 {
     logEvent (Q_FUNC_INFO, "Start", Debug);
     logLevel = _b;
     logEvent (Q_FUNC_INFO, "END", Debug);
 }

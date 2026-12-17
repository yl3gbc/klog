#ifndef KLOG_DATABASE_H
#define KLOG_DATABASE_H
/***************************************************************************
                          database.h  -  description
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
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the          *
 *    GNU General Public License for more details.                           *
 *                                                                           *
 *    You should have received a copy of the GNU General Public License      *
 *    along with KLog.  If not, see <https://www.gnu.org/licenses/>.         *
 *                                                                           *
 *****************************************************************************/

#include <QObject>
//#include<QtCore/QtCore>
//#include<QtCore/QObject>
#include <QSqlDatabase>
#include <QMessageBox>
#include <QSqlQuery>
#include <QtSql>
#include <QString>
#include <QDateTime>
#include <QInputDialog>
#include <QProgressDialog>
#include "queryexecutor.h"
#include "duckdbdriver.h"
#include "../utilities.h"
#include "../frequency.h"
#include "../global.h"
#include "../klogdefinitions.h"

class QSqlRelationalTableModel;
const float DBVersionf = 1.0f; // Version of the DuckDB logbook structure created by this KLogNG.

class DataBase : public QObject
{
    Q_OBJECT
    friend class tst_DataBase;
    friend class tst_DataBaseModeSync;

public:
    DataBase(const QString &_parentClass, const QString &_DBName);
    DataBase(const QString &_parentClass, const QString &_softVersion, const QString &_DBName);
    //virtual ~DataBase();
    ~DataBase();

    bool beginTransaction();
    bool commitTransaction();
    bool rollbackTransaction();

    QString getSoftVersion();
    float getDBVersion();
    QString getDBName();

    bool createConnection(const QString &function, bool newDB=false);    // If true that means that we are creating the DB,
                                                // not just connecting to an existing one.
                                               // That will be done in the default path
    bool reConnect(const QString &_DBName);
    //bool setDir(const QString &_dir);
    QStringList getColumnNamesFromTable(const QString &_tableName);


    //KLOG_DEPRECATED bool isValidBand (const QString &b);
    //KLOG_DEPRECATED bool isValidMode (const QString &b, const bool _tmp=false);

    // qString getBandNameFromNumber(const int _n);
    //QHash<QString, int> getHashTableData(const DataTableHash _data);             //Returns a QHash from a Table (Band, Mode, World)
    // qString getModeNameFromNumber(const int _n, bool _tmp=false);
    // qString getSubModeNameFromNumber(const int _n, bool _tmp=false);

    //KLOG_DEPRECATED int getBandIdFromName(const QString &b);
    //KLOG_DEPRECATED int getModeIdFromName(const QString &b);
    //KLOG_DEPRECATED int getModeIdFromSubMode(const QString &b);


    //KLOG_DEPRECATED int getBandIdFromFreq(const QString &fr); //Freq should be in MHz // Move to dataproxy
    // bool isThisFreqInBand(const QString &b, const QString &fr); //Freq should be in MHz // Move to dataproxy

    //Frequency getFreqFromBandId(const int _i);

    //int getLogTypeNumber(const QString &_logType);
    // qString getLogTypeName(const int _logType);

    bool unMarkAllQSO();
    bool updateIfNeeded();
    void compress();

    QMultiMap<QString, int> fillCountryCodes();
    bool updateTheEntityTableISONames();

    //bool updateAwardWAZTable();
    int getNumberOfQsos(int _logNumber = -1);
    void setLogLevel (const DebugLogLevel _b);
    bool populateTablePrimarySubdivisions();
    bool isTheDBCreated();
//private slots:
//    void slotPrintErrors(QString _func, QString _msg, int _level);

private:
    bool execQuery(const QString &function, const QString &stringQuery);
    bool updateEntity (const QString &_codeString, const int _code);
    bool doesEntityTablehaveData();
    bool createDataBase();
    bool createTableWithId(const QString &_table, const QString &_columns); // Table with an id taken from its own sequence

    bool isTheTableExisting(const QString &_tableName);
    bool hasTheTableData(const QString &_tableName);
    bool updateDBVersion(QString _softV, QString _dbV);


    //bool updateLog(); // Updates the log table
    bool createTableLog();
    bool createLogIndexes(); // Indexes bandid/modeid/submode/lognumber on the "log" table.
    bool createTableLogs();
    bool createTableEntity();

    //bool createTableClubLogStatus();
    //bool populateTableClubLogStatus();

    bool createTableMode();
    bool populateTableMode();
    //bool populateTableModePSK(bool NoTmp);  //Refactored from populateTableMode
    //bool populateTableModeMFSK(bool NoTmp);
    bool populateTableWithModes(const QStringList& submodes, const QString& mode, const QString &cabrillo); // General function for modes

    bool createTableBand();
    bool populateTableBand();

    //bool recreateTableDXCC();
    //bool createTableAwardDXCC();
    //bool recreateTableWAZ();
    //bool createTableAwardWAZ();

    bool createTablePrimarySubdivisions();


    bool createTableSatellites();
    bool populateTableSatellites();

    bool createTablePropModes();
    bool populatePropagationModes();

    bool createTableContest();
    bool createTableSupportedContest();
    bool populateContestData();

    bool populateTableSupportedContest();
    //bool createAndPopulateQSLSentRecStatus();
    bool createAndPopulateContinents();
    bool createAndPopulateAnt_path_enumeration();
    //bool recreateTableQSO_CompleteEnumeration();
    //bool createAndPopulateQSO_CompleteEnumeration();
    bool createAndPopulateAwardEnumeration();
    bool createAndPopulateARRLSectEnumeration();

    bool createTableQSL_Via_enumeration();
    bool populateTableQSL_Via_enumeration();

    //void showError();

    //bool moveFromModeIdToSubmodeId();

    void queryErrorManagement(const QString &_functionFailed, const QString &errorCodeS, const QString &_nativeError, const QString &_failedQuery);
    void logEvent(const QString &_func, const QString &_msg, DebugLogLevel _level);

    DebugLogLevel logLevel;
    bool created;
    float dbVersion;    // The current version of the DB. May differ from latestReaded if we are updating the DB!
    QString dbConnectionName;
    QString softVersion;
    float latestReaded; // The latest version of DB readed in the DB itself
    //bool inMemoryOnly; // The DB is to be created in memory, no file support... Faster but less safe!
    // qDateTime date;


    //KLOG_DEPRECATED QHash<int, QString> bandIDHash;
    //KLOG_DEPRECATED QHash<int, Frequency> freqBandIDHash;  // Validate if it is still needed, move to dataproxy


    // qMap<QString, int> bandQMap;
    // qMap<QString, int> modeQMap;

    Utilities *util;
    QueryExecutor *exe;

    QSqlDatabase db;
    QString dbDir, dbName;

    QStringList insertPreparedQueries, insertQueryFields;
    QSqlQuery preparedQuery;

    int constrid; // Just an id for the constructor to check who is being executed at one specific time

signals:
    //void queryError(QString functionFailed, QString errorCodeS, QString nativeError, QString failedQuery); // To alert about any failed query execution
    void debugLog (QString _func, QString _msg, DebugLogLevel _level);
};

#endif // DATABASE_H


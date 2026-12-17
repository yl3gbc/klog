#include "duckdbdriver.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMetaType>
#include <QMutex>
#include <QMutexLocker>
#include <QSqlDatabase>
#include <QSqlDriverCreator>
#include <QSqlError>
#include <QSqlField>
#include <QSqlIndex>
#include <QSqlRecord>
#include <QTime>
#include <QVariant>
#include <QDebug>

#include "duckdb.h"

namespace {

// ------------------------------------------------------------------ helpers

QSqlError makeError(const QString &text, const char *dbText,
                    QSqlError::ErrorType type = QSqlError::UnknownError)
{
    // DuckDB messages start with the kind of error ("Constraint Error: Duplicate key ...").
    // That kind is the native error code, see DuckDBDriver::isConstraintViolation().
    const QString message = QString::fromUtf8(dbText ? dbText : "");
    QString code;
    const int colon = message.indexOf(QLatin1Char(':'));
    if (colon > 0 && message.left(colon).endsWith(QLatin1String(" Error")))
        code = message.left(colon);
    return QSqlError(QStringLiteral("DuckDB: ") + text, message, type, code);
}

// Development aid: KLOGNG_SQL_TRACE=1 prints every failed statement with DuckDB's message.
void traceFailure(const QString &sql, const char *dbText)
{
    static const bool enabled = qEnvironmentVariableIsSet("KLOGNG_SQL_TRACE");
    if (enabled)
        qWarning().noquote() << "[DuckDB] FAILED:" << (dbText ? dbText : "?") << "\n    SQL:" << sql.left(600);
}

QString sqlLiteral(const QString &s)
{
    QString r = s;
    r.replace(QLatin1Char('\''), QStringLiteral("''"));
    return r;
}

QString takeString(char *p)
{
    if (!p)
        return QString();
    const QString s = QString::fromUtf8(p);
    duckdb_free(p);
    return s;
}

QMetaType::Type metaForDuckType(duckdb_type t)
{
    switch (t) {
    case DUCKDB_TYPE_BOOLEAN:
        return QMetaType::Bool;
    case DUCKDB_TYPE_TINYINT:
    case DUCKDB_TYPE_SMALLINT:
    case DUCKDB_TYPE_INTEGER:
    case DUCKDB_TYPE_BIGINT:
    case DUCKDB_TYPE_UTINYINT:
    case DUCKDB_TYPE_USMALLINT:
    case DUCKDB_TYPE_UINTEGER:
    case DUCKDB_TYPE_HUGEINT:
    case DUCKDB_TYPE_UHUGEINT:
        return QMetaType::LongLong;
    case DUCKDB_TYPE_UBIGINT:
        return QMetaType::ULongLong;
    case DUCKDB_TYPE_FLOAT:
    case DUCKDB_TYPE_DOUBLE:
    case DUCKDB_TYPE_DECIMAL:
        return QMetaType::Double;
    case DUCKDB_TYPE_BLOB:
        return QMetaType::QByteArray;
    default:
        return QMetaType::QString;      // text, dates, times, UUID, enums, ...
    }
}

QMetaType::Type metaForTypeName(const QString &typeName)
{
    const QString t = typeName.toUpper();
    if (t == QLatin1String("BOOLEAN"))
        return QMetaType::Bool;
    static const QStringList ints = {
        QStringLiteral("TINYINT"), QStringLiteral("SMALLINT"), QStringLiteral("INTEGER"),
        QStringLiteral("BIGINT"), QStringLiteral("UTINYINT"), QStringLiteral("USMALLINT"),
        QStringLiteral("UINTEGER"), QStringLiteral("HUGEINT"), QStringLiteral("UHUGEINT")};
    if (ints.contains(t))
        return QMetaType::LongLong;
    if (t == QLatin1String("UBIGINT"))
        return QMetaType::ULongLong;
    if (t == QLatin1String("FLOAT") || t == QLatin1String("DOUBLE")
            || t.startsWith(QLatin1String("DECIMAL")))
        return QMetaType::Double;
    if (t == QLatin1String("BLOB"))
        return QMetaType::QByteArray;
    return QMetaType::QString;
}

// ------------------------------------------- one DuckDB instance per file

struct SharedDb {
    duckdb_database db = nullptr;
    int refs = 0;
};

QMutex &registryMutex()
{
    static QMutex m;
    return m;
}

QHash<QString, SharedDb> &registry()
{
    static QHash<QString, SharedDb> h;
    return h;
}

const QString kMemoryKey = QStringLiteral(":memory:");

} // namespace

// ============================================================== the driver

class DuckDBDriverPrivate
{
public:
    duckdb_connection con = nullptr;
    QString key;
};

class DuckDBResult : public QSqlResult
{
public:
    explicit DuckDBResult(const DuckDBDriver *drv)
        : QSqlResult(drv)
    {
    }
    ~DuckDBResult() override { cleanup(); }

    QVariant handle() const override { return QVariant(); }

    // Used by the driver for its own catalogue queries.
    QList<QStringList> allRowsAsStrings(const QString &sql, int columns);

protected:
    QVariant data(int index) override;
    bool isNull(int index) override;
    bool reset(const QString &query) override;
    bool fetch(int i) override;
    bool fetchFirst() override;
    bool fetchLast() override;
    int size() override;
    int numRowsAffected() override;
    QSqlRecord record() const override;
    QVariant lastInsertId() const override { return QVariant(); }
    bool prepare(const QString &query) override;
    bool exec() override;

private:
    struct ColInfo {
        QString name;
        duckdb_type type = DUCKDB_TYPE_INVALID;
        int decimalScale = 0;
        duckdb_type decimalInternal = DUCKDB_TYPE_INVALID;
        duckdb_type enumInternal = DUCKDB_TYPE_INVALID;
        QStringList enumDict;
    };
    struct ChunkCol {
        const char *data = nullptr;
        uint64_t *validity = nullptr;
    };

    duckdb_connection con() const;
    void cleanupResult();
    void cleanup();
    bool adopt(duckdb_result &r);
    int chunkOf(qint64 row) const;

    QList<ColInfo> m_colInfo;
    QList<duckdb_data_chunk> m_chunks;
    QList<qint64> m_chunkStart;       // first row of every chunk
    QList<ChunkCol> m_vecs;           // chunk-major: chunk * m_cols + column
    duckdb_prepared_statement m_stmt = nullptr;
    qint64 m_rows = 0;
    int m_cols = 0;
    int m_affected = -1;
};

DuckDBDriver::DuckDBDriver(QObject *parent)
    : QSqlDriver(parent)
    , d(new DuckDBDriverPrivate)
{
}

DuckDBDriver::~DuckDBDriver()
{
    close();
    delete d;
}

bool DuckDBDriver::isConstraintViolation(const QSqlError &error)
{
    return error.nativeErrorCode() == QLatin1String("Constraint Error");
}

void DuckDBDriver::registerDriver()
{
    static QMutex m;
    QMutexLocker lock(&m);
    if (!QSqlDatabase::isDriverAvailable(QLatin1String(driverName())))
        QSqlDatabase::registerSqlDriver(QLatin1String(driverName()),
                                        new QSqlDriverCreator<DuckDBDriver>);
}

bool DuckDBDriver::hasFeature(DriverFeature f) const
{
    switch (f) {
    case Transactions:
    case PreparedQueries:
    case PositionalPlaceholders:
    case Unicode:
    case BLOB:
    case QuerySize:
        return true;
    default:
        return false;      // incl. LastInsertId: use INSERT ... RETURNING
    }
}

void *DuckDBDriver::connection() const
{
    return d->con;
}

bool DuckDBDriver::open(const QString &db, const QString &, const QString &,
                        const QString &, int, const QString &connOpts)
{
    if (isOpen())
        close();

    const bool memory = db.isEmpty() || db == kMemoryKey;
    const QString key = memory ? kMemoryKey : QFileInfo(db).absoluteFilePath();

    QMutexLocker lock(&registryMutex());
    auto &reg = registry();
    auto it = reg.find(key);
    if (it == reg.end()) {
        duckdb_config cfg = nullptr;
        bool haveCfg = false;
        if (!connOpts.trimmed().isEmpty()
                && duckdb_create_config(&cfg) == DuckDBSuccess) {
            haveCfg = true;
            // connOpts: "access_mode=READ_ONLY;threads=2"
            const QStringList opts = connOpts.split(QLatin1Char(';'), Qt::SkipEmptyParts);
            for (const QString &o : opts) {
                const int eq = o.indexOf(QLatin1Char('='));
                if (eq <= 0)
                    continue;
                duckdb_set_config(cfg, o.left(eq).trimmed().toUtf8().constData(),
                                  o.mid(eq + 1).trimmed().toUtf8().constData());
            }
        }
        duckdb_database h = nullptr;
        char *err = nullptr;
        const QByteArray path = memory ? QByteArray() : QFile::encodeName(key);
        const duckdb_state st = duckdb_open_ext(memory ? nullptr : path.constData(),
                                                &h, haveCfg ? cfg : nullptr, &err);
        if (haveCfg)
            duckdb_destroy_config(&cfg);
        if (st != DuckDBSuccess) {
            setLastError(makeError(QStringLiteral("cannot open database"), err,
                                   QSqlError::ConnectionError));
            if (err)
                duckdb_free(err);
            setOpenError(true);
            return false;
        }
        SharedDb sd;
        sd.db = h;
        it = reg.insert(key, sd);
    }

    duckdb_connection con = nullptr;
    if (duckdb_connect(it->db, &con) != DuckDBSuccess) {
        setLastError(makeError(QStringLiteral("cannot connect"), nullptr,
                               QSqlError::ConnectionError));
        if (it->refs == 0) {
            duckdb_close(&it->db);
            reg.erase(it);
        }
        setOpenError(true);
        return false;
    }
    it->refs++;
    d->con = con;
    d->key = key;
    setOpen(true);
    setOpenError(false);
    return true;
}

void DuckDBDriver::close()
{
    if (!d->con && !isOpen())
        return;
    QMutexLocker lock(&registryMutex());
    if (d->con) {
        duckdb_disconnect(&d->con);
        d->con = nullptr;
    }
    auto &reg = registry();
    auto it = reg.find(d->key);
    if (it != reg.end() && --it->refs <= 0) {
        duckdb_close(&it->db);
        reg.erase(it);
    }
    d->key.clear();
    setOpen(false);
    setOpenError(false);
}

QSqlResult *DuckDBDriver::createResult() const
{
    return new DuckDBResult(this);
}

bool DuckDBDriver::runStatement(const QString &sql)
{
    if (!d->con) {
        setLastError(makeError(QStringLiteral("database not open"), nullptr,
                               QSqlError::ConnectionError));
        return false;
    }
    duckdb_result r;
    const QByteArray q = sql.toUtf8();
    if (duckdb_query(d->con, q.constData(), &r) != DuckDBSuccess) {
        setLastError(makeError(QStringLiteral("statement failed"),
                               duckdb_result_error(&r), QSqlError::StatementError));
        duckdb_destroy_result(&r);
        return false;
    }
    duckdb_destroy_result(&r);
    return true;
}

QList<QStringList> DuckDBDriver::queryStrings(const QString &sql, int columns) const
{
    DuckDBResult res(this);
    return res.allRowsAsStrings(sql, columns);
}

bool DuckDBDriver::beginTransaction()
{
    return runStatement(QStringLiteral("BEGIN TRANSACTION"));
}

bool DuckDBDriver::commitTransaction()
{
    return runStatement(QStringLiteral("COMMIT"));
}

bool DuckDBDriver::rollbackTransaction()
{
    return runStatement(QStringLiteral("ROLLBACK"));
}

QStringList DuckDBDriver::tables(QSql::TableType type) const
{
    QStringList kinds;
    if (type & QSql::Tables) {
        kinds << QStringLiteral("'BASE TABLE'") << QStringLiteral("'LOCAL TEMPORARY'");
    }
    if (type & QSql::Views)
        kinds << QStringLiteral("'VIEW'");
    if (kinds.isEmpty())
        return QStringList();
    const QString sql = QStringLiteral(
        "SELECT table_name FROM information_schema.tables "
        "WHERE table_type IN (%1) AND table_schema NOT IN ('information_schema','pg_catalog') "
        "ORDER BY table_name").arg(kinds.join(QLatin1Char(',')));
    QStringList out;
    for (const QStringList &r : queryStrings(sql, 1))
        out << r.value(0);
    return out;
}

QSqlRecord DuckDBDriver::record(const QString &tableName) const
{
    QString t = tableName;
    if (isIdentifierEscaped(t, TableName))
        t = stripDelimiters(t, TableName);

    const QString sql = QStringLiteral(
        "SELECT column_name, data_type, CAST(is_nullable AS VARCHAR), coalesce(column_default,'') "
        "FROM duckdb_columns() WHERE table_name = '%1' AND NOT internal "
        "ORDER BY column_index").arg(sqlLiteral(t));

    QSqlRecord rec;
    for (const QStringList &r : queryStrings(sql, 4)) {
        QSqlField f(r.value(0), QMetaType(metaForTypeName(r.value(1))), t);
        f.setRequired(r.value(2) == QLatin1String("false"));
        f.setAutoValue(r.value(3).startsWith(QLatin1String("nextval")));
        rec.append(f);
    }
    return rec;
}

QSqlIndex DuckDBDriver::primaryIndex(const QString &tableName) const
{
    QString t = tableName;
    if (isIdentifierEscaped(t, TableName))
        t = stripDelimiters(t, TableName);

    QSqlIndex idx(t, QStringLiteral("PRIMARY"));
    const QSqlRecord rec = record(tableName);
    const QString sql = QStringLiteral(
        "SELECT unnest(constraint_column_names) FROM duckdb_constraints() "
        "WHERE table_name = '%1' AND constraint_type = 'PRIMARY KEY'").arg(sqlLiteral(t));
    for (const QStringList &r : queryStrings(sql, 1)) {
        const int pos = rec.indexOf(r.value(0));
        if (pos >= 0)
            idx.append(rec.field(pos));
    }
    return idx;
}

QString DuckDBDriver::escapeIdentifier(const QString &identifier, IdentifierType) const
{
    QString res = identifier;
    if (!identifier.isEmpty() && !identifier.startsWith(QLatin1Char('"'))
            && !identifier.endsWith(QLatin1Char('"'))) {
        res.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        res.prepend(QLatin1Char('"')).append(QLatin1Char('"'));
        res.replace(QLatin1Char('.'), QStringLiteral("\".\""));
    }
    return res;
}

// ============================================================== the result

namespace {

bool supportedType(duckdb_type t)
{
    switch (t) {
    case DUCKDB_TYPE_SQLNULL:
    case DUCKDB_TYPE_BOOLEAN:
    case DUCKDB_TYPE_TINYINT:
    case DUCKDB_TYPE_SMALLINT:
    case DUCKDB_TYPE_INTEGER:
    case DUCKDB_TYPE_BIGINT:
    case DUCKDB_TYPE_UTINYINT:
    case DUCKDB_TYPE_USMALLINT:
    case DUCKDB_TYPE_UINTEGER:
    case DUCKDB_TYPE_UBIGINT:
    case DUCKDB_TYPE_HUGEINT:
    case DUCKDB_TYPE_UHUGEINT:
    case DUCKDB_TYPE_FLOAT:
    case DUCKDB_TYPE_DOUBLE:
    case DUCKDB_TYPE_DECIMAL:
    case DUCKDB_TYPE_VARCHAR:
    case DUCKDB_TYPE_BLOB:
    case DUCKDB_TYPE_DATE:
    case DUCKDB_TYPE_TIME:
    case DUCKDB_TYPE_TIMESTAMP:
    case DUCKDB_TYPE_TIMESTAMP_S:
    case DUCKDB_TYPE_TIMESTAMP_MS:
    case DUCKDB_TYPE_TIMESTAMP_NS:
    case DUCKDB_TYPE_TIMESTAMP_TZ:
    case DUCKDB_TYPE_ENUM:
        return true;
    default:
        return false;
    }
}

QString pad(qint64 v, int width)
{
    return QStringLiteral("%1").arg(v, width, 10, QLatin1Char('0'));
}

QString timePart(int hour, int minute, int second, int micros)
{
    QString s = pad(hour, 2) + QLatin1Char(':') + pad(minute, 2) + QLatin1Char(':') + pad(second, 2);
    if (micros != 0)
        s += QLatin1Char('.') + pad(micros, 6);
    return s;
}

QString timestampText(int64_t micros, bool tz)
{
    const duckdb_timestamp_struct ts = duckdb_from_timestamp(duckdb_timestamp{micros});
    QString s = pad(ts.date.year, 4) + QLatin1Char('-') + pad(ts.date.month, 2) + QLatin1Char('-')
                + pad(ts.date.day, 2) + QLatin1Char(' ')
                + timePart(ts.time.hour, ts.time.min, ts.time.sec, ts.time.micros);
    if (tz)
        s += QStringLiteral("+00");
    return s;
}

// Integer of a DECIMAL's / ENUM's internal type, as double / index.
double decimalRaw(duckdb_type internal, const char *p, qint64 i)
{
    switch (internal) {
    case DUCKDB_TYPE_SMALLINT:
        return double(reinterpret_cast<const int16_t *>(p)[i]);
    case DUCKDB_TYPE_INTEGER:
        return double(reinterpret_cast<const int32_t *>(p)[i]);
    case DUCKDB_TYPE_BIGINT:
        return double(reinterpret_cast<const int64_t *>(p)[i]);
    default:
        return duckdb_hugeint_to_double(reinterpret_cast<const duckdb_hugeint *>(p)[i]);
    }
}

qint64 enumIndex(duckdb_type internal, const char *p, qint64 i)
{
    switch (internal) {
    case DUCKDB_TYPE_UTINYINT:
        return reinterpret_cast<const uint8_t *>(p)[i];
    case DUCKDB_TYPE_USMALLINT:
        return reinterpret_cast<const uint16_t *>(p)[i];
    default:
        return reinterpret_cast<const uint32_t *>(p)[i];
    }
}

} // namespace

duckdb_connection DuckDBResult::con() const
{
    const DuckDBDriver *drv = static_cast<const DuckDBDriver *>(driver());
    return drv ? static_cast<duckdb_connection>(drv->connection()) : nullptr;
}

void DuckDBResult::cleanupResult()
{
    for (duckdb_data_chunk &ch : m_chunks)
        duckdb_destroy_data_chunk(&ch);
    m_chunks.clear();
    m_chunkStart.clear();
    m_vecs.clear();
    m_colInfo.clear();
    m_rows = 0;
    m_cols = 0;
    m_affected = -1;
    setSelect(false);
    setActive(false);
    setAt(QSql::BeforeFirstRow);
}

void DuckDBResult::cleanup()
{
    cleanupResult();
    if (m_stmt) {
        duckdb_destroy_prepare(&m_stmt);
        m_stmt = nullptr;
    }
}

// Takes over a finished duckdb_result: reads the column information, pulls all
// data chunks out of it (the chunk API) and destroys the result.
bool DuckDBResult::adopt(duckdb_result &r)
{
    m_cols = int(duckdb_column_count(&r));
    const bool isSel = duckdb_result_return_type(r) == DUCKDB_RESULT_TYPE_QUERY_RESULT
                       && m_cols > 0;

    for (int c = 0; c < m_cols; ++c) {
        ColInfo ci;
        ci.name = QString::fromUtf8(duckdb_column_name(&r, idx_t(c)));
        ci.type = duckdb_column_type(&r, idx_t(c));
        if (isSel && !supportedType(ci.type)) {
            setLastError(makeError(
                QStringLiteral("column \"%1\" has a type that KLogNG cannot read (type id %2)")
                    .arg(ci.name).arg(int(ci.type)),
                nullptr, QSqlError::StatementError));
            duckdb_destroy_result(&r);
            cleanupResult();
            return false;
        }
        if (ci.type == DUCKDB_TYPE_DECIMAL || ci.type == DUCKDB_TYPE_ENUM) {
            duckdb_logical_type lt = duckdb_column_logical_type(&r, idx_t(c));
            if (ci.type == DUCKDB_TYPE_DECIMAL) {
                ci.decimalScale = int(duckdb_decimal_scale(lt));
                ci.decimalInternal = duckdb_decimal_internal_type(lt);
            } else {
                ci.enumInternal = duckdb_enum_internal_type(lt);
                const uint32_t n = duckdb_enum_dictionary_size(lt);
                for (uint32_t k = 0; k < n; ++k)
                    ci.enumDict << takeString(duckdb_enum_dictionary_value(lt, k));
            }
            duckdb_destroy_logical_type(&lt);
        }
        m_colInfo << ci;
    }

    if (isSel) {
        qint64 start = 0;
        for (;;) {
            duckdb_data_chunk ch = duckdb_fetch_chunk(r);
            if (!ch)
                break;
            const idx_t n = duckdb_data_chunk_get_size(ch);
            if (n == 0) {
                duckdb_destroy_data_chunk(&ch);
                continue;
            }
            m_chunks << ch;
            m_chunkStart << start;
            for (int c = 0; c < m_cols; ++c) {
                duckdb_vector v = duckdb_data_chunk_get_vector(ch, idx_t(c));
                ChunkCol cc;
                cc.data = static_cast<const char *>(duckdb_vector_get_data(v));
                cc.validity = duckdb_vector_get_validity(v);
                m_vecs << cc;
            }
            start += qint64(n);
        }
        m_rows = start;
        m_affected = -1;
    } else {
        m_affected = int(duckdb_rows_changed(&r));
    }
    duckdb_destroy_result(&r);

    setSelect(isSel);
    setActive(true);
    setAt(QSql::BeforeFirstRow);
    return true;
}

int DuckDBResult::chunkOf(qint64 row) const
{
    const auto it = std::upper_bound(m_chunkStart.cbegin(), m_chunkStart.cend(), row);
    return int(it - m_chunkStart.cbegin()) - 1;
}

bool DuckDBResult::reset(const QString &query)
{
    cleanup();
    const duckdb_connection c = con();
    if (!driver() || !driver()->isOpen() || driver()->isOpenError() || !c) {
        setLastError(makeError(QStringLiteral("database not open"), nullptr,
                               QSqlError::ConnectionError));
        return false;
    }
    if (query.trimmed().isEmpty()) {
        setLastError(makeError(QStringLiteral("empty query"), nullptr,
                               QSqlError::StatementError));
        return false;
    }
    const QByteArray sql = query.toUtf8();
    duckdb_result r;
    if (duckdb_query(c, sql.constData(), &r) != DuckDBSuccess) {
        traceFailure(query, duckdb_result_error(&r));
        setLastError(makeError(QStringLiteral("cannot execute statement"),
                               duckdb_result_error(&r), QSqlError::StatementError));
        duckdb_destroy_result(&r);
        return false;
    }
    return adopt(r);
}

bool DuckDBResult::prepare(const QString &query)
{
    cleanup();
    const duckdb_connection c = con();
    if (!driver() || !driver()->isOpen() || driver()->isOpenError() || !c) {
        setLastError(makeError(QStringLiteral("database not open"), nullptr,
                               QSqlError::ConnectionError));
        return false;
    }
    if (query.trimmed().isEmpty()) {
        setLastError(makeError(QStringLiteral("empty query"), nullptr,
                               QSqlError::StatementError));
        return false;
    }
    const QByteArray sql = query.toUtf8();
    duckdb_prepared_statement s = nullptr;
    if (duckdb_prepare(c, sql.constData(), &s) != DuckDBSuccess) {
        traceFailure(query, s ? duckdb_prepare_error(s) : nullptr);
        setLastError(makeError(QStringLiteral("cannot prepare statement"),
                               s ? duckdb_prepare_error(s) : nullptr,
                               QSqlError::StatementError));
        if (s)
            duckdb_destroy_prepare(&s);
        return false;
    }
    m_stmt = s;
    return true;
}

namespace {

// An empty string aimed at a non-text parameter (DATE, TIME, TIMESTAMP, number,
// BOOLEAN) means "no value": KLogNG edits and imports produce "" for a cleared
// field, and DuckDB would reject it as a malformed date or number.
bool emptyMeansNull(duckdb_prepared_statement s, idx_t idx)
{
    switch (duckdb_param_type(s, idx)) {
    case DUCKDB_TYPE_INVALID:
    case DUCKDB_TYPE_VARCHAR:
    case DUCKDB_TYPE_BLOB:
        return false;
    default:
        return true;
    }
}

// Qt 6 does not call a QVariant holding a null QString "null", but KLog has
// always stored an unset text field as SQL NULL (and "" as an empty string),
// and its queries rely on that difference. Same rule as Qt's own SQL drivers.
bool isNullValue(const QVariant &v)
{
    if (v.isNull())
        return true;
    switch (v.typeId()) {
    case QMetaType::QString:
        return v.toString().isNull();
    case QMetaType::QByteArray:
        return v.toByteArray().isNull();
    case QMetaType::QDate:
        return !v.toDate().isValid();
    case QMetaType::QTime:
        return !v.toTime().isValid();
    case QMetaType::QDateTime:
        return !v.toDateTime().isValid();
    default:
        return false;
    }
}

bool bindOne(duckdb_prepared_statement s, idx_t idx, const QVariant &v)
{
    if (isNullValue(v))
        return duckdb_bind_null(s, idx) == DuckDBSuccess;

    switch (v.typeId()) {
    case QMetaType::Bool:
        return duckdb_bind_boolean(s, idx, v.toBool()) == DuckDBSuccess;
    case QMetaType::Short:
    case QMetaType::Int:
    case QMetaType::Long:
    case QMetaType::LongLong:
    case QMetaType::UShort:
    case QMetaType::UInt:
    case QMetaType::ULong:
        return duckdb_bind_int64(s, idx, v.toLongLong()) == DuckDBSuccess;
    case QMetaType::ULongLong:
        return duckdb_bind_uint64(s, idx, v.toULongLong()) == DuckDBSuccess;
    case QMetaType::Float:
    case QMetaType::Double:
        return duckdb_bind_double(s, idx, v.toDouble()) == DuckDBSuccess;
    case QMetaType::QByteArray: {
        const QByteArray b = v.toByteArray();
        return duckdb_bind_blob(s, idx, b.constData(), idx_t(b.size())) == DuckDBSuccess;
    }
    default:
        break;
    }

    QString text;
    switch (v.typeId()) {
    case QMetaType::QDate:
        text = v.toDate().toString(Qt::ISODate);
        break;
    case QMetaType::QTime:
        text = v.toTime().toString(QStringLiteral("HH:mm:ss.zzz"));
        break;
    case QMetaType::QDateTime:
        text = v.toDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
        break;
    default:
        text = v.toString();
        break;
    }
    if (text.isEmpty() && emptyMeansNull(s, idx))
        return duckdb_bind_null(s, idx) == DuckDBSuccess;
    const QByteArray u = text.toUtf8();
    return duckdb_bind_varchar_length(s, idx, u.constData(), idx_t(u.size())) == DuckDBSuccess;
}

} // namespace

bool DuckDBResult::exec()
{
    if (!m_stmt) {
        setLastError(makeError(QStringLiteral("statement not prepared"), nullptr,
                               QSqlError::StatementError));
        return false;
    }
    cleanupResult();

    const QVariantList values = boundValues();
    const idx_t expected = duckdb_nparams(m_stmt);
    if (idx_t(values.size()) != expected) {
        setLastError(makeError(
            QStringLiteral("parameter count mismatch (%1 given, %2 expected)")
                .arg(values.size()).arg(expected),
            nullptr, QSqlError::StatementError));
        return false;
    }

    duckdb_clear_bindings(m_stmt);
    for (int i = 0; i < values.size(); ++i) {
        if (!bindOne(m_stmt, idx_t(i + 1), values.at(i))) {
            setLastError(makeError(QStringLiteral("cannot bind parameter %1").arg(i + 1),
                                   duckdb_prepare_error(m_stmt), QSqlError::StatementError));
            return false;
        }
    }

    duckdb_result r;
    if (duckdb_execute_prepared(m_stmt, &r) != DuckDBSuccess) {
        traceFailure(lastQuery(), duckdb_result_error(&r));
        setLastError(makeError(QStringLiteral("cannot execute statement"),
                               duckdb_result_error(&r), QSqlError::StatementError));
        duckdb_destroy_result(&r);
        return false;
    }
    return adopt(r);
}

bool DuckDBResult::fetch(int i)
{
    if (!isActive() || !isSelect() || i < 0)
        return false;
    if (i >= m_rows) {
        setAt(QSql::AfterLastRow);
        return false;
    }
    setAt(i);
    return true;
}

bool DuckDBResult::fetchFirst()
{
    return fetch(0);
}

bool DuckDBResult::fetchLast()
{
    return fetch(int(m_rows) - 1);
}

int DuckDBResult::size()
{
    return (isActive() && isSelect()) ? int(m_rows) : -1;
}

int DuckDBResult::numRowsAffected()
{
    return m_affected;
}

QSqlRecord DuckDBResult::record() const
{
    QSqlRecord rec;
    for (const ColInfo &ci : m_colInfo)
        rec.append(QSqlField(ci.name, QMetaType(metaForDuckType(ci.type))));
    return rec;
}

bool DuckDBResult::isNull(int index)
{
    if (!isSelect() || index < 0 || index >= m_cols)
        return true;
    const int row = at();
    if (row < 0 || row >= m_rows)
        return true;
    if (m_colInfo.at(index).type == DUCKDB_TYPE_SQLNULL)
        return true;
    const int ch = chunkOf(row);
    const ChunkCol &vc = m_vecs.at(ch * m_cols + index);
    return vc.validity && !duckdb_validity_row_is_valid(vc.validity, idx_t(row - m_chunkStart.at(ch)));
}

QVariant DuckDBResult::data(int index)
{
    if (!isSelect() || index < 0 || index >= m_cols)
        return QVariant();
    const int row = at();
    if (row < 0 || row >= m_rows)
        return QVariant();

    const ColInfo &ci = m_colInfo.at(index);
    if (isNull(index))
        // A null QString, whatever the column type: toString() is "", toInt() 0,
        // isNull() true. A typed null (e.g. qlonglong) would give "0" from
        // toString(), which KLog's ADIF export and models would then show.
        return QVariant(QMetaType::fromType<QString>());

    const int chunk = chunkOf(row);
    const ChunkCol &vc = m_vecs.at(chunk * m_cols + index);
    const char *p = vc.data;
    const qint64 i = row - m_chunkStart.at(chunk);

    switch (ci.type) {
    case DUCKDB_TYPE_BOOLEAN:
        return QVariant(reinterpret_cast<const bool *>(p)[i]);
    case DUCKDB_TYPE_TINYINT:
        return QVariant(qlonglong(reinterpret_cast<const int8_t *>(p)[i]));
    case DUCKDB_TYPE_SMALLINT:
        return QVariant(qlonglong(reinterpret_cast<const int16_t *>(p)[i]));
    case DUCKDB_TYPE_INTEGER:
        return QVariant(qlonglong(reinterpret_cast<const int32_t *>(p)[i]));
    case DUCKDB_TYPE_BIGINT:
        return QVariant(qlonglong(reinterpret_cast<const int64_t *>(p)[i]));
    case DUCKDB_TYPE_UTINYINT:
        return QVariant(qlonglong(reinterpret_cast<const uint8_t *>(p)[i]));
    case DUCKDB_TYPE_USMALLINT:
        return QVariant(qlonglong(reinterpret_cast<const uint16_t *>(p)[i]));
    case DUCKDB_TYPE_UINTEGER:
        return QVariant(qlonglong(reinterpret_cast<const uint32_t *>(p)[i]));
    case DUCKDB_TYPE_UBIGINT:
        return QVariant(qulonglong(reinterpret_cast<const uint64_t *>(p)[i]));
    case DUCKDB_TYPE_HUGEINT: {
        // SUM() of integers is a HUGEINT: give a number when it fits.
        const duckdb_hugeint h = reinterpret_cast<const duckdb_hugeint *>(p)[i];
        if (h.upper == 0 && h.lower <= quint64(std::numeric_limits<qint64>::max()))
            return QVariant(qlonglong(h.lower));
        if (h.upper == -1 && h.lower >= (quint64(1) << 63))
            return QVariant(qlonglong(qint64(h.lower)));
        return QVariant(duckdb_hugeint_to_double(h));
    }
    case DUCKDB_TYPE_UHUGEINT: {
        const duckdb_uhugeint h = reinterpret_cast<const duckdb_uhugeint *>(p)[i];
        if (h.upper == 0 && h.lower <= quint64(std::numeric_limits<qint64>::max()))
            return QVariant(qlonglong(h.lower));
        return QVariant(duckdb_uhugeint_to_double(h));
    }
    case DUCKDB_TYPE_FLOAT:
        return QVariant(double(reinterpret_cast<const float *>(p)[i]));
    case DUCKDB_TYPE_DOUBLE:
        return QVariant(reinterpret_cast<const double *>(p)[i]);
    case DUCKDB_TYPE_DECIMAL:
        return QVariant(decimalRaw(ci.decimalInternal, p, i) / std::pow(10.0, ci.decimalScale));
    case DUCKDB_TYPE_VARCHAR: {
        duckdb_string_t s = reinterpret_cast<const duckdb_string_t *>(p)[i];
        return QVariant(QString::fromUtf8(duckdb_string_t_data(&s), int(duckdb_string_t_length(s))));
    }
    case DUCKDB_TYPE_BLOB: {
        duckdb_string_t s = reinterpret_cast<const duckdb_string_t *>(p)[i];
        return QVariant(QByteArray(duckdb_string_t_data(&s), int(duckdb_string_t_length(s))));
    }
    case DUCKDB_TYPE_DATE: {
        const duckdb_date_struct d =
            duckdb_from_date(duckdb_date{reinterpret_cast<const int32_t *>(p)[i]});
        return QVariant(pad(d.year, 4) + QLatin1Char('-') + pad(d.month, 2) + QLatin1Char('-')
                        + pad(d.day, 2));
    }
    case DUCKDB_TYPE_TIME: {
        const duckdb_time_struct t =
            duckdb_from_time(duckdb_time{reinterpret_cast<const int64_t *>(p)[i]});
        return QVariant(timePart(t.hour, t.min, t.sec, t.micros));
    }
    case DUCKDB_TYPE_TIMESTAMP:
        return QVariant(timestampText(reinterpret_cast<const int64_t *>(p)[i], false));
    case DUCKDB_TYPE_TIMESTAMP_TZ:
        return QVariant(timestampText(reinterpret_cast<const int64_t *>(p)[i], true));
    case DUCKDB_TYPE_TIMESTAMP_S:
        return QVariant(timestampText(reinterpret_cast<const int64_t *>(p)[i] * 1000000, false));
    case DUCKDB_TYPE_TIMESTAMP_MS:
        return QVariant(timestampText(reinterpret_cast<const int64_t *>(p)[i] * 1000, false));
    case DUCKDB_TYPE_TIMESTAMP_NS: {
        const int64_t ns = reinterpret_cast<const int64_t *>(p)[i];
        const int64_t us = ns >= 0 ? ns / 1000 : -((-ns + 999) / 1000);
        return QVariant(timestampText(us, false));
    }
    case DUCKDB_TYPE_ENUM: {
        const qint64 k = enumIndex(ci.enumInternal, p, i);
        return QVariant(k >= 0 && k < ci.enumDict.size() ? ci.enumDict.at(int(k)) : QString());
    }
    default:
        return QVariant();
    }
}

QList<QStringList> DuckDBResult::allRowsAsStrings(const QString &sql, int columns)
{
    QList<QStringList> out;
    if (!reset(sql) || !isSelect())
        return out;
    for (int r = 0; r < m_rows; ++r) {
        setAt(r);
        QStringList line;
        for (int c = 0; c < columns && c < m_cols; ++c)
            line << data(c).toString();
        out << line;
    }
    return out;
}

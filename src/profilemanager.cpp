#include "profilemanager.h"
#include <QSqlDatabase>
#include <QSqlError>
#include <QVariant>
#include <QObject>
#include <QDebug>
#include <QSettings>

bool ProfileManager::exec(QSqlQuery &q, const char *ctx) const
{
    if (q.exec())
        return true;
    qWarning() << "ProfileManager" << ctx << "SQL:" << q.lastError().text();
    return false;
}


// Every statement is DuckDB SQL.
//
// There are no FOREIGN KEY constraints on purpose: DuckDB checks them against rows
// that the same transaction has already deleted, so a profile could not be deleted
// together with its variants and QSOs in one transaction, and an UPDATE of an
// indexed column of a referenced row always fails. The references
// (variant / club / QSO -> profile) are kept by this class: it checks the profile
// before it inserts, and deleteProfile() removes the children first.
//
// Counts the changes of profiles and variants; whoever caches an answer of
// resolveStation() compares it with the number it saw when it cached.
static int s_profileGeneration = 0;

int ProfileManager::generation()
{
    return s_profileGeneration;
}

bool ProfileManager::tableExists(const QString &name) const
{
    return QSqlDatabase::database().tables(QSql::Tables)
               .contains(name, Qt::CaseInsensitive);
}

bool ProfileManager::ensureSchema(QString *errorOut)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        if (errorOut) *errorOut = QStringLiteral("Database is not open");
        return false;
    }
    const QStringList ddl = {
        QStringLiteral("CREATE SEQUENCE IF NOT EXISTS seq_profile_id START 1"),
        QStringLiteral("CREATE SEQUENCE IF NOT EXISTS seq_variant_id START 1"),

        QStringLiteral(
        "CREATE TABLE IF NOT EXISTS profiles ("
        " profile_id INTEGER PRIMARY KEY DEFAULT nextval('seq_profile_id'),"
        " callsign VARCHAR NOT NULL UNIQUE,"
        " operator_name VARCHAR, gridsquare VARCHAR, qth VARCHAR,"
        " cq_zone INTEGER, itu_zone INTEGER, dxcc INTEGER,"
        " default_rig VARCHAR, default_antenna VARCHAR, default_tx_pwr DOUBLE,"
        " qsl_via VARCHAR, comment VARCHAR,"
        // KLog "My Data" fields
        " name VARCHAR, address1 VARCHAR, address2 VARCHAR, address3 VARCHAR,"
        " address4 VARCHAR, city VARCHAR, zip_code VARCHAR, province VARCHAR,"
        " country VARCHAR, rig1 VARCHAR, rig2 VARCHAR, rig3 VARCHAR,"
        " antenna1 VARCHAR, antenna2 VARCHAR, antenna3 VARCHAR, power DOUBLE,"
        // online services
        " clublog_email VARCHAR, clublog_pass VARCHAR, clublog_app_pass VARCHAR,"
        " qrz_user VARCHAR, qrz_pass VARCHAR, qrz_logbook_key VARCHAR,"
        " eqsl_call VARCHAR, eqsl_pass VARCHAR,"
        " lotw_user VARCHAR, lotw_pass VARCHAR,"
        " created_at TIMESTAMP DEFAULT current_timestamp)"),
        QStringLiteral("ALTER TABLE profiles ADD COLUMN IF NOT EXISTS first_name VARCHAR"),
        QStringLiteral("ALTER TABLE profiles ADD COLUMN IF NOT EXISTS last_name VARCHAR"),
        QStringLiteral(
        "CREATE TABLE IF NOT EXISTS profile_services ("
        " profile_id INTEGER NOT NULL,"
        " service VARCHAR NOT NULL,"
        " enabled BOOLEAN NOT NULL DEFAULT TRUE,"
        " user_name VARCHAR, password VARCHAR,"
        " PRIMARY KEY (profile_id, service))"),
        QStringLiteral(
        "CREATE TABLE IF NOT EXISTS clubs ("
        " club VARCHAR PRIMARY KEY,"
        " logo BLOB,"
        " manual BOOLEAN NOT NULL DEFAULT FALSE,"
        " CHECK (logo IS NULL OR octet_length(logo) <= 65536))"),

        QStringLiteral(
        "CREATE TABLE IF NOT EXISTS profile_variants ("
        " variant_id INTEGER PRIMARY KEY DEFAULT nextval('seq_variant_id'),"
        " profile_id INTEGER NOT NULL,"
        " station_callsign VARCHAR NOT NULL,"
        " kind VARCHAR NOT NULL DEFAULT 'BASE'"
        "   CHECK (kind IN ('BASE','P','M','MM','AM','CONTEST','OTHER')),"
        " gridsquare VARCHAR,"
        " dxcc_counts BOOLEAN NOT NULL DEFAULT TRUE,"
        " note VARCHAR,"
        " UNIQUE (profile_id, station_callsign))"),

        QStringLiteral(
        "CREATE TABLE IF NOT EXISTS profile_clubs ("
        " profile_id INTEGER NOT NULL,"
        " club VARCHAR NOT NULL,"
        " member_nr VARCHAR,"
        " manual BOOLEAN NOT NULL DEFAULT FALSE,"
        " PRIMARY KEY (profile_id, club))"),

        // The clubs of the station worked, one row per club, so that award
        // queries stay plain.
        QStringLiteral(
        "CREATE TABLE IF NOT EXISTS qso_clubs ("
        " qso_id BIGINT NOT NULL,"
        " club VARCHAR NOT NULL,"
        " member_nr VARCHAR,"
        " PRIMARY KEY (qso_id, club))"),
        QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_qso_clubs_club ON qso_clubs(club)")
    };
    QSqlQuery q(db);
    for (const QString &s : ddl) {
        if (!q.exec(s)) {
            qWarning() << "ProfileManager schema SQL:" << q.lastError().text() << s;
            if (errorOut) *errorOut = q.lastError().text();
            return false;
        }
    }
    return true;
}

// A QSO gets its profile from the station callsign it was made with (there is
// no trigger: DuckDB has none, so the one place that inserts a QSO calls this): the part before "/" is the profile, the whole
// callsign is the variant (YL3GBC/P -> profile YL3GBC, variant YL3GBC/P).
bool ProfileManager::resolveStation(const QString &stationCall,
                                    int *profileId, int *variantId) const
{
    if (profileId) *profileId = -1;
    if (variantId) *variantId = -1;
    const QString full = stationCall.trimmed().toUpper();
    if (full.isEmpty()) return false;
    const QString base = full.section(QLatin1Char('/'), 0, 0);

    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral("SELECT profile_id FROM profiles WHERE callsign=:c"));
    q.bindValue(QStringLiteral(":c"), base);
    if (!exec(q, "resolveProfile") || !q.next()) return false;
    const int pid = q.value(0).toInt();
    if (profileId) *profileId = pid;

    if (variantId && full != base) {
        q.prepare(QStringLiteral(
            "SELECT variant_id FROM profile_variants "
            "WHERE profile_id=:p AND station_callsign=:s"));
        q.bindValue(QStringLiteral(":p"), pid);
        q.bindValue(QStringLiteral(":s"), full);
        if (exec(q, "resolveVariant") && q.next())
            *variantId = q.value(0).toInt();
    }
    return true;
}


QList<Profile> ProfileManager::listProfiles() const
{
    QList<Profile> out;
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral(
        "SELECT p.profile_id, p.callsign, p.operator_name, p.gridsquare, p.qth,"
        " p.cq_zone, p.itu_zone, p.dxcc, p.comment,"
        " (SELECT count(*) FROM log WHERE log.profile_id = p.profile_id) "
        "FROM profiles p ORDER BY p.callsign"));
    if (!exec(q, "listProfiles")) return out;
    while (q.next()) {
        Profile p;
        p.id = q.value(0).toInt();
        p.callsign = q.value(1).toString();
        p.operatorName = q.value(2).toString();
        p.gridsquare = q.value(3).toString();
        p.qth = q.value(4).toString();
        p.cqZone = q.value(5).toInt();
        p.ituZone = q.value(6).toInt();
        p.dxcc = q.value(7).toInt();
        p.comment = q.value(8).toString();
        p.qsoCount = q.value(9).toInt();
        out.append(p);
    }
    return out;
}

Profile ProfileManager::getProfile(int id) const
{
    Profile p;
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral(
        "SELECT profile_id, callsign, operator_name, gridsquare, qth,"
        " cq_zone, itu_zone, dxcc, comment, name, address1, address2, address3,"
        " address4, city, zip_code, province, country, rig1, rig2, rig3,"
        " antenna1, antenna2, antenna3, power,"
        " clublog_email, clublog_pass, clublog_app_pass,"
        " qrz_user, qrz_pass, qrz_logbook_key,"
        " eqsl_call, eqsl_pass, lotw_user, lotw_pass"
        " FROM profiles WHERE profile_id = :id"));
    q.bindValue(QStringLiteral(":id"), id);
    if (exec(q, "getProfile") && q.next()) {
        p.id = q.value(0).toInt();
        p.callsign = q.value(1).toString();
        p.operatorName = q.value(2).toString();
        p.gridsquare = q.value(3).toString();
        p.qth = q.value(4).toString();
        p.cqZone = q.value(5).toInt();
        p.ituZone = q.value(6).toInt();
        p.dxcc = q.value(7).toInt();
        p.comment = q.value(8).toString();
        p.name = q.value(9).toString();
        p.address1 = q.value(10).toString();
        p.address2 = q.value(11).toString();
        p.address3 = q.value(12).toString();
        p.address4 = q.value(13).toString();
        p.city = q.value(14).toString();
        p.zipCode = q.value(15).toString();
        p.province = q.value(16).toString();
        p.country = q.value(17).toString();
        p.rig1 = q.value(18).toString();
        p.rig2 = q.value(19).toString();
        p.rig3 = q.value(20).toString();
        p.antenna1 = q.value(21).toString();
        p.antenna2 = q.value(22).toString();
        p.antenna3 = q.value(23).toString();
        p.power = q.value(24).toDouble();
        p.clublogEmail   = q.value(25).toString();
        p.clublogPass    = q.value(26).toString();
        p.clublogAppPass = q.value(27).toString();
        p.qrzUser        = q.value(28).toString();
        p.qrzPass        = q.value(29).toString();
        p.qrzLogbookKey  = q.value(30).toString();
        p.eqslCall       = q.value(31).toString();
        p.eqslPass       = q.value(32).toString();
        p.lotwUser       = q.value(33).toString();
        p.lotwPass       = q.value(34).toString();
    }
    return p;
}

int ProfileManager::createProfile(const Profile &p)
{
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral(
        "INSERT INTO profiles (callsign, operator_name, gridsquare, qth,"
        " cq_zone, itu_zone, dxcc, comment) "
        "VALUES (:c,:o,:g,:q,:cq,:itu,:dx,:cm) RETURNING profile_id"));
    q.bindValue(QStringLiteral(":c"),  p.callsign.trimmed().toUpper());
    q.bindValue(QStringLiteral(":o"),  p.operatorName);
    q.bindValue(QStringLiteral(":g"),  p.gridsquare);
    q.bindValue(QStringLiteral(":q"),  p.qth);
    q.bindValue(QStringLiteral(":cq"), p.cqZone);
    q.bindValue(QStringLiteral(":itu"),p.ituZone);
    q.bindValue(QStringLiteral(":dx"), p.dxcc);
    q.bindValue(QStringLiteral(":cm"), p.comment);
    if (!exec(q, "createProfile") || !q.next()) return -1;
    ++s_profileGeneration;
    return q.value(0).toInt();
}

bool ProfileManager::updateProfile(const Profile &p)
{
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral(
        "UPDATE profiles SET callsign=:c, operator_name=:o, gridsquare=:g,"
        " qth=:q, cq_zone=:cq, itu_zone=:itu, dxcc=:dx, comment=:cm,"
        " name=:nm, address1=:a1, address2=:a2, address3=:a3, address4=:a4,"
        " city=:ct, zip_code=:zp, province=:pv, country=:co,"
        " rig1=:r1, rig2=:r2, rig3=:r3,"
        " antenna1=:n1, antenna2=:n2, antenna3=:n3, power=:pw,"
        " clublog_email=:ce, clublog_pass=:cp, clublog_app_pass=:ca,"
        " qrz_user=:qu, qrz_pass=:qp, qrz_logbook_key=:qk,"
        " eqsl_call=:ec, eqsl_pass=:ep,"
        " lotw_user=:lu, lotw_pass=:lp "
        "WHERE profile_id=:id"));
    q.bindValue(QStringLiteral(":c"),  p.callsign.trimmed().toUpper());
    q.bindValue(QStringLiteral(":o"),  p.operatorName);
    q.bindValue(QStringLiteral(":g"),  p.gridsquare);
    q.bindValue(QStringLiteral(":q"),  p.qth);
    q.bindValue(QStringLiteral(":cq"), p.cqZone);
    q.bindValue(QStringLiteral(":itu"),p.ituZone);
    q.bindValue(QStringLiteral(":dx"), p.dxcc);
    q.bindValue(QStringLiteral(":cm"), p.comment);
    q.bindValue(QStringLiteral(":nm"), p.name);
    q.bindValue(QStringLiteral(":a1"), p.address1);
    q.bindValue(QStringLiteral(":a2"), p.address2);
    q.bindValue(QStringLiteral(":a3"), p.address3);
    q.bindValue(QStringLiteral(":a4"), p.address4);
    q.bindValue(QStringLiteral(":ct"), p.city);
    q.bindValue(QStringLiteral(":zp"), p.zipCode);
    q.bindValue(QStringLiteral(":pv"), p.province);
    q.bindValue(QStringLiteral(":co"), p.country);
    q.bindValue(QStringLiteral(":r1"), p.rig1);
    q.bindValue(QStringLiteral(":r2"), p.rig2);
    q.bindValue(QStringLiteral(":r3"), p.rig3);
    q.bindValue(QStringLiteral(":n1"), p.antenna1);
    q.bindValue(QStringLiteral(":n2"), p.antenna2);
    q.bindValue(QStringLiteral(":n3"), p.antenna3);
    q.bindValue(QStringLiteral(":pw"), p.power);
    q.bindValue(QStringLiteral(":ce"), p.clublogEmail);
    q.bindValue(QStringLiteral(":cp"), p.clublogPass);
    q.bindValue(QStringLiteral(":ca"), p.clublogAppPass);
    q.bindValue(QStringLiteral(":qu"), p.qrzUser);
    q.bindValue(QStringLiteral(":qp"), p.qrzPass);
    q.bindValue(QStringLiteral(":qk"), p.qrzLogbookKey);
    q.bindValue(QStringLiteral(":ec"), p.eqslCall);
    q.bindValue(QStringLiteral(":ep"), p.eqslPass);
    q.bindValue(QStringLiteral(":lu"), p.lotwUser);
    q.bindValue(QStringLiteral(":lp"), p.lotwPass);
    q.bindValue(QStringLiteral(":id"), p.id);
    ++s_profileGeneration;
    return exec(q, "updateProfile");
}

bool ProfileManager::deleteProfile(int id, QString *errorOut, bool deleteQsos)
{
    const int n = qsoCount(id);
    if (n > 0 && !deleteQsos) {
        if (errorOut)
            *errorOut = QObject::tr("The profile holds %1 QSOs. Export them to ADIF "
                                    "or move them to another profile first.").arg(n);
        return false;
    }
    const QString call = getProfile(id).callsign.trimmed().toUpper();
    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();
    QSqlQuery q(db);
    // One transaction: either everything is deleted or nothing is.
    auto fail = [&](const char *ctx) {
        if (errorOut) *errorOut = q.lastError().text();
        qWarning() << "ProfileManager" << ctx << "SQL:" << q.lastError().text();
        db.rollback();
        return false;
    };
    if (n > 0) {
        // The user chose to delete the QSOs together with the profile.
        q.prepare(QStringLiteral(
            "DELETE FROM qso_clubs WHERE qso_id IN "
            "(SELECT id FROM log WHERE profile_id=:id)"));
        q.bindValue(QStringLiteral(":id"), id);
        if (!q.exec()) return fail("deleteQsoClubsOfProfile");
        q.prepare(QStringLiteral("DELETE FROM log WHERE profile_id=:id"));
        q.bindValue(QStringLiteral(":id"), id);
        if (!q.exec()) return fail("deleteQsosOfProfile");
    }
    if (!call.isEmpty() && tableExists(QStringLiteral("logs"))) {
        // The log header of this station (table "logs") goes too, so a profile
        // created later with the same callsign finds nothing of the old one.
        // Kept if any remaining QSO still uses it.
        q.prepare(QStringLiteral(
            "DELETE FROM logs WHERE "
            " split_part(upper(trim(stationcall)), '/', 1) = :call "
            " AND id NOT IN (SELECT lognumber FROM log WHERE lognumber IS NOT NULL)"));
        q.bindValue(QStringLiteral(":call"), call);
        if (!q.exec()) return fail("deleteLogHeadersOfProfile");
    }
    q.prepare(QStringLiteral("DELETE FROM profile_clubs WHERE profile_id=:id"));
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec()) return fail("deleteClubsOfProfile");
    q.prepare(QStringLiteral("DELETE FROM profile_variants WHERE profile_id=:id"));
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec()) return fail("deleteVariantsOfProfile");
    q.prepare(QStringLiteral("DELETE FROM profiles WHERE profile_id=:id"));
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec()) return fail("deleteProfile");
    if (!db.commit()) {
        if (errorOut) *errorOut = db.lastError().text();
        db.rollback();
        return false;
    }
    ++s_profileGeneration;
    return true;
}

int ProfileManager::qsoCount(int profileId) const
{
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral("SELECT count(*) FROM log WHERE profile_id=:id"));
    q.bindValue(QStringLiteral(":id"), profileId);
    if (exec(q, "qsoCount") && q.next())
        return q.value(0).toInt();
    return 0;
}

QList<int> ProfileManager::qsoIds(int profileId) const
{
    QList<int> out;
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral("SELECT id FROM log WHERE profile_id=:id ORDER BY id"));
    q.bindValue(QStringLiteral(":id"), profileId);
    if (!exec(q, "qsoIds")) return out;
    while (q.next())
        out.append(q.value(0).toInt());
    return out;
}

QList<ProfileVariant> ProfileManager::listVariants(int profileId) const
{
    QList<ProfileVariant> out;
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral(
        "SELECT variant_id, profile_id, station_callsign, kind, gridsquare,"
        " dxcc_counts FROM profile_variants WHERE profile_id=:id "
        "ORDER BY station_callsign"));
    q.bindValue(QStringLiteral(":id"), profileId);
    if (!exec(q, "listVariants")) return out;
    while (q.next()) {
        ProfileVariant v;
        v.id = q.value(0).toInt();
        v.profileId = q.value(1).toInt();
        v.stationCallsign = q.value(2).toString();
        v.kind = q.value(3).toString();
        v.gridsquare = q.value(4).toString();
        v.dxccCounts = q.value(5).toBool();
        out.append(v);
    }
    return out;
}

int ProfileManager::createVariant(const ProfileVariant &v)
{
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral(
        "INSERT INTO profile_variants (profile_id, station_callsign, kind,"
        " gridsquare, dxcc_counts) "
        "SELECT :p,:s,:k,:g,:d WHERE EXISTS "
        "(SELECT 1 FROM profiles WHERE profile_id=:p) RETURNING variant_id"));
    q.bindValue(QStringLiteral(":p"), v.profileId);
    q.bindValue(QStringLiteral(":s"), v.stationCallsign.trimmed().toUpper());
    q.bindValue(QStringLiteral(":k"), v.kind);
    q.bindValue(QStringLiteral(":g"), v.gridsquare);
    q.bindValue(QStringLiteral(":d"), v.dxccCounts);
    if (!exec(q, "createVariant") || !q.next()) return -1;
    ++s_profileGeneration;
    return q.value(0).toInt();
}

bool ProfileManager::deleteVariant(int variantId)
{
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral("DELETE FROM profile_variants WHERE variant_id=:id"));
    q.bindValue(QStringLiteral(":id"), variantId);
    ++s_profileGeneration;
    return exec(q, "deleteVariant");
}


bool ProfileManager::saveSettingsToProfile(int profileId, const QString &cfgFile)
{
    if (profileId < 0) return false;
    Profile p = getProfile(profileId);
    if (p.id < 0) return false;

    QSettings st(cfgFile, QSettings::IniFormat);
    st.beginGroup(QStringLiteral("UserData"));
    const QString call = st.value(QStringLiteral("Callsign")).toString().trimmed().toUpper();
    // zimi nemainam - tas ir profila identitate
    if (!call.isEmpty() && call != p.callsign)
    {
        st.endGroup();
        return false;   // Setup pusē nomainita zime - neparrakstam profilu
    }
    p.operatorName = st.value(QStringLiteral("Operators")).toString();
    p.name         = st.value(QStringLiteral("Name")).toString();
    p.gridsquare   = st.value(QStringLiteral("StationLocator")).toString();
    p.cqZone       = st.value(QStringLiteral("CQz")).toInt();
    p.ituZone      = st.value(QStringLiteral("ITUz")).toInt();
    p.address1     = st.value(QStringLiteral("Address1")).toString();
    p.address2     = st.value(QStringLiteral("Address2")).toString();
    p.address3     = st.value(QStringLiteral("Address3")).toString();
    p.address4     = st.value(QStringLiteral("Address4")).toString();
    p.city         = st.value(QStringLiteral("City")).toString();
    p.zipCode      = st.value(QStringLiteral("ZipCode")).toString();
    p.province     = st.value(QStringLiteral("ProvinceState")).toString();
    p.country      = st.value(QStringLiteral("Country")).toString();
    p.rig1         = st.value(QStringLiteral("Rig1")).toString();
    p.rig2         = st.value(QStringLiteral("Rig2")).toString();
    p.rig3         = st.value(QStringLiteral("Rig3")).toString();
    p.antenna1     = st.value(QStringLiteral("Antenna1")).toString();
    p.antenna2     = st.value(QStringLiteral("Antenna2")).toString();
    p.antenna3     = st.value(QStringLiteral("Antenna3")).toString();
    p.power        = st.value(QStringLiteral("Power")).toDouble();
    st.endGroup();

    st.beginGroup(QStringLiteral("ClubLog"));
    p.clublogEmail   = st.value(QStringLiteral("ClubLogEmail")).toString();
    p.clublogPass    = st.value(QStringLiteral("ClubLogPass")).toString();
    p.clublogAppPass = st.value(QStringLiteral("ClubLogAppPass")).toString();
    st.endGroup();

    st.beginGroup(QStringLiteral("QRZcom"));
    p.qrzUser       = st.value(QStringLiteral("QRZcomUser")).toString();
    p.qrzPass       = st.value(QStringLiteral("QRZcomPass")).toString();
    p.qrzLogbookKey = st.value(QStringLiteral("QRZcomLogBookKey")).toString();
    st.endGroup();

    st.beginGroup(QStringLiteral("eQSL"));
    p.eqslCall = st.value(QStringLiteral("eQSLCall")).toString();
    p.eqslPass = st.value(QStringLiteral("eQSLPass")).toString();
    st.endGroup();

    st.beginGroup(QStringLiteral("LoTW"));
    p.lotwUser = st.value(QStringLiteral("LoTWUser")).toString();
    p.lotwPass = st.value(QStringLiteral("LoTWPass")).toString();
    st.endGroup();

    return updateProfile(p);
}


QList<ProfileClub> ProfileManager::listClubs(int profileId) const
{
    QList<ProfileClub> out;
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral(
        "SELECT profile_id, club, member_nr FROM profile_clubs "
        "WHERE profile_id=:id ORDER BY club"));
    q.bindValue(QStringLiteral(":id"), profileId);
    if (!exec(q, "listClubs")) return out;
    while (q.next()) {
        ProfileClub c;
        c.profileId = q.value(0).toInt();
        c.club      = q.value(1).toString();
        c.memberNr  = q.value(2).toString();
        out.append(c);
    }
    return out;
}

bool ProfileManager::setClubs(int profileId, const QList<ProfileClub> &clubs)
{
    if (getProfile(profileId).id < 0) return false;
    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM profile_clubs WHERE profile_id=:id"));
    q.bindValue(QStringLiteral(":id"), profileId);
    if (!exec(q, "clearClubs")) { db.rollback(); return false; }
    for (const ProfileClub &c : clubs) {
        if (c.club.trimmed().isEmpty()) continue;
        q.prepare(QStringLiteral(
            "INSERT INTO profile_clubs (profile_id, club, member_nr) "
            "VALUES (:p, :c, :n)"));
        q.bindValue(QStringLiteral(":p"), profileId);
        q.bindValue(QStringLiteral(":c"), c.club.trimmed().toUpper());
        q.bindValue(QStringLiteral(":n"), c.memberNr.trimmed());
        if (!exec(q, "insertClub")) { db.rollback(); return false; }
    }
    db.commit();
    return true;
}

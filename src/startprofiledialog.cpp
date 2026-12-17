#include "startprofiledialog.h"
#include "clubmembers.h"
#include <QDir>
#include "world.h"
#include "setupdialog.h"
#include "dataproxy_duckdb.h"
#include "filemanager.h"

#include <QDebug>
#include <QStringList>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QDate>
#include <QTableWidget>
#include <QHeaderView>
#include <QCheckBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QSettings>
#include <QLineEdit>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QApplication>
#include <QStyleFactory>

static void forceLightPalette(QWidget *w)
{
    QPalette p;
    p.setColor(QPalette::Window,          QColor(0xf0,0xf0,0xf0));
    p.setColor(QPalette::WindowText,      Qt::black);
    p.setColor(QPalette::Base,            Qt::white);
    p.setColor(QPalette::AlternateBase,   QColor(0xe9,0xe9,0xe9));
    p.setColor(QPalette::Text,            Qt::black);
    p.setColor(QPalette::Button,          QColor(0xf0,0xf0,0xf0));
    p.setColor(QPalette::ButtonText,      Qt::black);
    p.setColor(QPalette::Highlight,       QColor(0x30,0x8c,0xc6));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase,     Qt::white);
    p.setColor(QPalette::ToolTipText,     Qt::black);
    w->setPalette(p);
}

static const char *SETT_OPEN_LAST   = "profiles/openLastOnStart";
static const char *SETT_LAST_PROFILE= "profiles/lastProfileId";

#include <QDir>
// Tas pats ini fails, ko lieto KLog (Utilities::getCfgFile ekvivalents)
#include <QFile>
#include <QTextStream>

// Ieraksta aktiva profila vardu ~/.klogng/active-profile un nodrosina,
// ka profilam ir savs klogrc (pirmaja reize nokope esoso).
static void writeActiveProfile(const QString &callsign)
{
    const QString home = QDir::homePath() + QStringLiteral("/.klogng");
    QFile ap(home + QStringLiteral("/active-profile"));
    if (ap.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QTextStream out(&ap);
        out << callsign;
        ap.close();
    }
    const QString pdir = home + QStringLiteral("/profiles/") + callsign;
    QDir().mkpath(pdir);
    const QString pcfg = pdir + QStringLiteral("/klogrc");
    if (!QFile::exists(pcfg))
        QFile::copy(home + QStringLiteral("/klogrc"), pcfg);
}

static QString klogngCfgFile()
{
    const QString home = QDir::homePath() + QStringLiteral("/.klogng");
    QFile ap(home + QStringLiteral("/active-profile"));
    if (ap.exists() && ap.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        const QString n = QString::fromUtf8(ap.readAll()).trimmed();
        ap.close();
        if (!n.isEmpty())
            return home + QStringLiteral("/profiles/") + n + QStringLiteral("/klogrc");
    }
    return home + QStringLiteral("/klogrc");
}

// A deleted profile must leave nothing behind outside the database either:
// its own settings folder ~/.klogng/profiles/<CALL>/ is removed, so a profile
// created later with the same callsign starts clean and the old settings do
// not come back. The deleted profile is also forgotten as the "last used" and
// as the active profile.
static void forgetProfileFiles(const QString &callsign, int id)
{
    const QString home     = QDir::homePath() + QStringLiteral("/.klogng");
    const QString profRoot = home + QStringLiteral("/profiles");
    const QString call     = callsign.trimmed();

    // Only a plain folder name directly under ~/.klogng/profiles may be removed.
    const bool plainName = !call.isEmpty()
            && !call.contains(QLatin1Char('/')) && !call.contains(QLatin1Char('\\'))
            && !call.contains(QLatin1String(".."));

    // 1. No config may keep pointing to the deleted profile as the one to open.
    QStringList cfgs;
    cfgs << home + QStringLiteral("/klogrc");
    const QStringList subs = QDir(profRoot).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &s : subs)
        if (!plainName || s.compare(call, Qt::CaseInsensitive) != 0)
            cfgs << profRoot + QLatin1Char('/') + s + QStringLiteral("/klogrc");
    for (const QString &cfg : cfgs)
    {
        if (!QFile::exists(cfg))
            continue;
        QSettings st(cfg, QSettings::IniFormat);
        if (st.value(QLatin1String(SETT_LAST_PROFILE), -1).toInt() == id)
        {
            st.remove(QLatin1String(SETT_LAST_PROFILE));
            st.setValue(QLatin1String(SETT_OPEN_LAST), false);
        }
    }

    if (!plainName)
        return;

    // 2. If it was the active profile, there is no active profile any more.
    QFile ap(home + QStringLiteral("/active-profile"));
    if (ap.exists() && ap.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        const QString n = QString::fromUtf8(ap.readAll()).trimmed();
        ap.close();
        if (n.compare(call, Qt::CaseInsensitive) == 0)
            ap.remove();
    }

    // 3. Its own settings folder.
    QDir pdir(profRoot + QLatin1Char('/') + call);
    if (pdir.exists() && !pdir.removeRecursively())
        qWarning() << "Could not remove the settings folder" << pdir.absolutePath();
}

StartProfileDialog::StartProfileDialog(ProfileManager *pm_, World *world_, DataProxy_DuckDB *dp_, QWidget *parent)
    : QDialog(parent), pm(pm_), world(world_), dataProxy(dp_)
{
    setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    forceLightPalette(this);
    setWindowTitle(tr("Select profile"));
    setModal(true);
    resize(420, 380);

    table = new QTableWidget(this);
    table->setColumnCount(3);
    table->setHorizontalHeaderLabels({tr("Callsign"), tr("QSOs"), tr("Note")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(table, &QTableWidget::cellDoubleClicked,
            this, [this](int, int){ openSelected(); });

    openBtn   = new QPushButton(tr("Open"), this);
    auto *newBtn = new QPushButton(tr("New profile"), this);
    editBtn   = new QPushButton(tr("Edit"), this);
    deleteBtn = new QPushButton(tr("Delete"), this);
    auto *cancelBtn = new QPushButton(tr("Cancel"), this);
    openBtn->setDefault(true);

    connect(openBtn,   &QPushButton::clicked, this, &StartProfileDialog::openSelected);
    connect(newBtn,    &QPushButton::clicked, this, &StartProfileDialog::newProfile);
    connect(editBtn,   &QPushButton::clicked, this, &StartProfileDialog::editSelected);
    connect(deleteBtn, &QPushButton::clicked, this, &StartProfileDialog::deleteSelected);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    openLastCheck = new QCheckBox(tr("Open this profile automatically next time"), this);
    QSettings sett(klogngCfgFile(), QSettings::IniFormat);
    openLastCheck->setChecked(sett.value(QLatin1String(SETT_OPEN_LAST), false).toBool());

    auto *btnCol = new QVBoxLayout;
    btnCol->addWidget(openBtn);
    btnCol->addWidget(cancelBtn);
    btnCol->addSpacing(16);
    btnCol->addWidget(newBtn);
    btnCol->addWidget(editBtn);
    btnCol->addWidget(deleteBtn);
    btnCol->addStretch();

    auto *mid = new QHBoxLayout;
    mid->addWidget(table, 1);
    mid->addLayout(btnCol);

    auto *root = new QVBoxLayout(this);
    root->addLayout(mid, 1);
    root->addWidget(openLastCheck);

    reload();
}

void StartProfileDialog::reload()
{
    const QList<Profile> profiles = pm->listProfiles();
    table->setRowCount(profiles.size());
    int row = 0;
    for (const Profile &p : profiles) {
        auto *c0 = new QTableWidgetItem(p.callsign);
        c0->setData(Qt::UserRole, p.id);
        table->setItem(row, 0, c0);
        table->setItem(row, 1, new QTableWidgetItem(QString::number(p.qsoCount)));
        table->setItem(row, 2, new QTableWidgetItem(p.comment));
        ++row;
    }
    const bool any = !profiles.isEmpty();
    openBtn->setEnabled(any);
    editBtn->setEnabled(any);
    deleteBtn->setEnabled(any);
    if (any)
        table->selectRow(0);
}

int StartProfileDialog::currentRowProfileId() const
{
    const int row = table->currentRow();
    if (row < 0) return -1;
    return table->item(row, 0)->data(Qt::UserRole).toInt();
}

void StartProfileDialog::openSelected()
{
    const int id = currentRowProfileId();
    if (id < 0) return;
    selectedId = id;
    QSettings sett(klogngCfgFile(), QSettings::IniFormat);
    sett.setValue(QLatin1String(SETT_OPEN_LAST), openLastCheck->isChecked());
    sett.setValue(QLatin1String(SETT_LAST_PROFILE), id);
    accept();
}

#include <QTabWidget>
#include <QListWidget>
#include <QComboBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QTableWidget>
#include <QPushButton>
#include <QHeaderView>

static bool editProfileDialog(QWidget *parent, Profile &p, const QString &title, World *world, ProfileManager *pm, DataProxy_DuckDB *dp)

{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    dlg.resize(520, 460);

    auto *callP = new QLineEdit(p.callsign, &dlg);
    auto *operP = new QLineEdit(p.operatorName, &dlg);
    auto *gridP = new QLineEdit(p.gridsquare, &dlg);
    auto *qthP = new QLineEdit(p.qth, &dlg);
    auto *commentP = new QLineEdit(p.comment, &dlg);
    auto *nameP = new QLineEdit(p.name, &dlg);
    QLineEdit &call = *callP, &oper = *operP, &grid = *gridP,
              &qth = *qthP, &comment = *commentP, &name = *nameP;
    auto *cqzP = new QSpinBox(&dlg); auto *ituzP = new QSpinBox(&dlg);
    QSpinBox &cqz = *cqzP, &ituz = *ituzP;
    cqz.setRange(0, 40); cqz.setValue(p.cqZone);
    ituz.setRange(0, 90); ituz.setValue(p.ituZone);

    auto *a1P=new QLineEdit(p.address1,&dlg); auto *a2P=new QLineEdit(p.address2,&dlg);
    auto *a3P=new QLineEdit(p.address3,&dlg); auto *a4P=new QLineEdit(p.address4,&dlg);
    auto *cityP=new QLineEdit(p.city,&dlg); auto *zipP=new QLineEdit(p.zipCode,&dlg);
    auto *provP=new QLineEdit(p.province,&dlg); auto *countryP=new QLineEdit(p.country,&dlg);
    QLineEdit &a1=*a1P,&a2=*a2P,&a3=*a3P,&a4=*a4P,&city=*cityP,&zip=*zipP,&prov=*provP,&country=*countryP;

    auto *r1P=new QLineEdit(p.rig1,&dlg); auto *r2P=new QLineEdit(p.rig2,&dlg);
    auto *r3P=new QLineEdit(p.rig3,&dlg); auto *n1P=new QLineEdit(p.antenna1,&dlg);
    auto *n2P=new QLineEdit(p.antenna2,&dlg); auto *n3P=new QLineEdit(p.antenna3,&dlg);
    QLineEdit &r1=*r1P,&r2=*r2P,&r3=*r3P,&n1=*n1P,&n2=*n2P,&n3=*n3P;
    auto *pwrP = new QDoubleSpinBox(&dlg); QDoubleSpinBox &pwr = *pwrP;
    pwr.setRange(0, 10000); pwr.setDecimals(1); pwr.setSuffix(" W"); pwr.setValue(p.power);

    // Automatiska zonu/DXCC aizpilde pec zimes.
    // /MM un /AM: nav DXCC, neko neaizpildam (kustigi objekti).
    auto fillFromCallsign = [&call, &cqz, &ituz, &country, world]() {
            if (!world) return;
            const QString c = call.text().trimmed().toUpper();
            if (c.isEmpty()) return;
            if (c.endsWith(QStringLiteral("/MM")) || c.endsWith(QStringLiteral("/AM")))
                return;                       // juras/gaisa stacija - bez DXCC
            static bool ctyDone = false;
            if (!ctyDone) { ctyDone = true; if (!world->hasSpecialEntities()) { Utilities u(Q_FUNC_INFO); world->recreate(u.getCTYFile()); } }
            const int cq  = world->getQRZCqz(c);
            const int itu = world->getQRZItuz(c);
            const int dx  = world->getQRZARRLId(c);
            if (dx < 0) return;               // prefikss nav atpazits
            if (cqz.value() == 0 && cq > 0)   cqz.setValue(cq);
            if (ituz.value() == 0 && itu > 0) ituz.setValue(itu);
            if (country.text().trimmed().isEmpty())
                country.setText(world->getEntityDataFromDXCC(dx).name);
    };
    QObject::connect(&call, &QLineEdit::editingFinished, fillFromCallsign);
    QObject::connect(&call, &QLineEdit::textEdited, [&call](const QString &t) { const int pos = call.cursorPosition(); call.setText(t.toUpper()); call.setCursorPosition(pos); });
    call.setText(call.text().toUpper());
    fillFromCallsign();   // uzreiz ari atverot dialogu (tuksiem laukiem)

    // Automatiska zonu/DXCC aizpilde pec zimes.
    // /MM un /AM: nav DXCC, neko neaizpildam (kustigi objekti).


    auto *tabsP = new QTabWidget(&dlg); QTabWidget &tabs = *tabsP;

    auto *wStationP = new QWidget(&dlg); QWidget &wStation = *wStationP; QFormLayout fs(&wStation);
    fs.addRow(QObject::tr("Callsign:"), &call);
    auto *scL = new QListWidget(&dlg); scL->setMaximumHeight(60);
    auto *scAdd = new QPushButton(QObject::tr("Add"), &dlg); auto *scDel = new QPushButton(QObject::tr("Delete"), &dlg);
    auto *scBtn = new QVBoxLayout; scBtn->addWidget(scAdd); scBtn->addWidget(scDel); scBtn->addStretch();
    auto *scRow = new QHBoxLayout; scRow->addWidget(scL, 1); scRow->addLayout(scBtn);
    fs.addRow(QObject::tr("Sub-callsigns:"), scRow);
    QObject::connect(scAdd, &QPushButton::clicked, [scL]() { auto *it = new QListWidgetItem(scL); it->setFlags(it->flags() | Qt::ItemIsEditable); scL->editItem(it); });
    QObject::connect(scDel, &QPushButton::clicked, [scL]() { delete scL->takeItem(scL->currentRow()); });
    auto *fnP=new QLineEdit(&dlg); auto *lnP=new QLineEdit(&dlg);
    fs.addRow(QObject::tr("First name:"), fnP);
    fs.addRow(QObject::tr("Last name:"), lnP);
    auto *onL = new QListWidget(&dlg); onL->setMaximumHeight(72);
    auto *onAdd = new QPushButton(QObject::tr("Add on-air names"), &dlg); auto *onDel = new QPushButton(QObject::tr("Delete"), &dlg);
    auto *onBtn = new QVBoxLayout; onBtn->addWidget(onAdd); onBtn->addWidget(onDel); onBtn->addStretch();
    auto *onRow = new QHBoxLayout; onRow->addWidget(onL, 1); onRow->addLayout(onBtn);
    fs.addRow(QObject::tr("On-air names:"), onRow);
    QObject::connect(onAdd, &QPushButton::clicked, [onL]() { auto *it = new QListWidgetItem(onL); it->setFlags(it->flags() | Qt::ItemIsEditable); onL->editItem(it); });
    QObject::connect(onDel, &QPushButton::clicked, [onL]() { delete onL->takeItem(onL->currentRow()); });
    auto *logName = new QComboBox(&dlg); logName->addItem(QObject::tr("Real name"));
    fs.addRow(QObject::tr("Name written to log:"), logName);
    auto refillLog = [onL, logName]() { const int k = logName->currentIndex(); logName->clear(); logName->addItem(QObject::tr("Real name")); for (int i = 0; i < onL->count(); ++i) logName->addItem(onL->item(i)->text()); logName->setCurrentIndex(k < logName->count() ? qMax(k, 0) : 0); };
    QObject::connect(onL->model(), &QAbstractItemModel::rowsInserted, refillLog);
    QObject::connect(onL->model(), &QAbstractItemModel::rowsRemoved, refillLog);
    QObject::connect(onL->model(), &QAbstractItemModel::dataChanged, refillLog);
    fs.addRow(QObject::tr("Operator name:"), &name);
    fs.addRow(QObject::tr("Operator callsigns:"), &oper);
    fs.addRow(QObject::tr("Locator:"), &grid);
    fs.addRow(QObject::tr("QTH:"), &qth);
    fs.addRow(QObject::tr("Address 1:"), &a1);
    fs.addRow(QObject::tr("Address 2:"), &a2);
    fs.addRow(QObject::tr("Address 3:"), &a3);
    fs.addRow(QObject::tr("Address 4:"), &a4);
    fs.addRow(QObject::tr("City:"), &city);
    fs.addRow(QObject::tr("Postal code:"), &zip);
    fs.addRow(QObject::tr("Province/State:"), &prov);
    fs.addRow(QObject::tr("Country:"), &country);
    fs.addRow(QObject::tr("CQ zone:"), &cqz);
    fs.addRow(QObject::tr("ITU zone:"), &ituz);
    fs.addRow(QObject::tr("Note:"), &comment);
    tabs.addTab(&wStation, QObject::tr("Station"));


    auto *wRigP = new QWidget(&dlg); QWidget &wRig = *wRigP; QFormLayout fr(&wRig);
    auto *hfRig = new QLineEdit(&dlg); fr.addRow(QObject::tr("HF transceiver:"), hfRig);
    auto *hfCov = new QComboBox(&dlg); hfCov->addItems({QStringLiteral("HF"), QStringLiteral("HF-UKV")}); fr.addRow(QObject::tr("Covers:"), hfCov);
    const QStringList bn = dp ? dp->getBandNames() : QStringList();
    auto *bFrom = new QComboBox(&dlg); auto *bTo = new QComboBox(&dlg); bFrom->addItems(bn); bTo->addItems(bn);
    auto *bRow = new QHBoxLayout; bRow->addWidget(bFrom); bRow->addWidget(bTo); fr.addRow(QObject::tr("Bands from / to:"), bRow); fr.setRowVisible(bRow, false);
    QObject::connect(hfCov, &QComboBox::currentIndexChanged, [&fr, bRow](int i) { fr.setRowVisible(bRow, i == 1); });
    auto *ukL = new QListWidget(&dlg); ukL->setMaximumHeight(72);
    auto *ukAdd = new QPushButton(QObject::tr("Add"), &dlg); auto *ukDel = new QPushButton(QObject::tr("Delete"), &dlg);
    auto *ukBtn = new QVBoxLayout; ukBtn->addWidget(ukAdd); ukBtn->addWidget(ukDel); ukBtn->addStretch();
    auto *ukRow = new QHBoxLayout; ukRow->addWidget(ukL, 1); ukRow->addLayout(ukBtn);
    fr.addRow(QObject::tr("VHF/UHF transceivers:"), ukRow);
    QObject::connect(ukAdd, &QPushButton::clicked, [ukL]() { auto *it = new QListWidgetItem(ukL); it->setFlags(it->flags() | Qt::ItemIsEditable); ukL->editItem(it); });
    QObject::connect(ukDel, &QPushButton::clicked, [ukL]() { delete ukL->takeItem(ukL->currentRow()); });
    r1.hide();
    r2.hide();
    r3.hide();
    auto addList = [&dlg, &fr](const QString &label) {
        auto *l = new QListWidget(&dlg); l->setMaximumHeight(72);
        auto *ad = new QPushButton(QObject::tr("Add"), &dlg); auto *de = new QPushButton(QObject::tr("Delete"), &dlg);
        auto *bt = new QVBoxLayout; bt->addWidget(ad); bt->addWidget(de); bt->addStretch();
        auto *rw = new QHBoxLayout; rw->addWidget(l, 1); rw->addLayout(bt); fr.addRow(label, rw);
        QObject::connect(ad, &QPushButton::clicked, [l]() { auto *it = new QListWidgetItem(l); it->setFlags(it->flags() | Qt::ItemIsEditable); l->editItem(it); });
        QObject::connect(de, &QPushButton::clicked, [l]() { delete l->takeItem(l->currentRow()); });
        return rw; };
    addList(QObject::tr("HF antennas:")); auto *ukAntRow = addList(QObject::tr("VHF/UHF antennas:"));
    auto ukVis = [&fr, ukAntRow, hfCov, ukL]() { fr.setRowVisible(ukAntRow, hfCov->currentIndex() == 1 || ukL->count() > 0); };
    ukVis(); QObject::connect(hfCov, &QComboBox::currentIndexChanged, ukVis);
    QObject::connect(ukL->model(), &QAbstractItemModel::rowsInserted, ukVis); QObject::connect(ukL->model(), &QAbstractItemModel::rowsRemoved, ukVis);
    n1.hide();
    n2.hide();
    n3.hide();
    fr.addRow(QObject::tr("Power:"), &pwr);
    tabs.addTab(&wRig, QObject::tr("Equipment"));
    auto *svT = new QTableWidget(7, 4, &dlg);
    svT->setHorizontalHeaderLabels({QObject::tr("Service"), QObject::tr("Use"), QObject::tr("User"), QObject::tr("Password")});
    const QStringList svN = {QStringLiteral("ClubLog"), QStringLiteral("QRZ"), QStringLiteral("eQSL"), QStringLiteral("LoTW"), QStringLiteral("HamQTH"), QStringLiteral("HRD Log"), QObject::tr("Paper")};
    for (int r = 0; r < svN.size(); ++r) {
        auto *nm = new QTableWidgetItem(svN.at(r)); nm->setFlags(Qt::ItemIsEnabled); svT->setItem(r, 0, nm);
        auto *us = new QTableWidgetItem(); us->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable); us->setCheckState(Qt::Unchecked); svT->setItem(r, 1, us);
        auto *un = new QTableWidgetItem(); svT->setItem(r, 2, un);
        if (r < 6) { auto *pw = new QLineEdit(svT); pw->setEchoMode(QLineEdit::Password); svT->setCellWidget(r, 3, pw); } else un->setFlags(Qt::NoItemFlags);
    }
    svT->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch); svT->verticalHeader()->hide();
    tabs.addTab(svT, QObject::tr("Services"));

    // --- Klubi ---
    auto *wClub = new QWidget(&dlg);
    auto *clubTable = new QTableWidget(wClub);
    clubTable->setColumnCount(2);
    clubTable->setHorizontalHeaderLabels({QObject::tr("Club"), QObject::tr("Member number")});
    clubTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    clubTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    auto *addClub = new QPushButton(QObject::tr("Add"), wClub);
    auto *delClub = new QPushButton(QObject::tr("Remove"), wClub);
    QObject::connect(addClub, &QPushButton::clicked, [clubTable]() {
        const int r = clubTable->rowCount();
        clubTable->insertRow(r);
        clubTable->setItem(r, 0, new QTableWidgetItem());
        clubTable->setItem(r, 1, new QTableWidgetItem());
        clubTable->editItem(clubTable->item(r, 0));
    });
    QObject::connect(delClub, &QPushButton::clicked, [clubTable]() {
        const int r = clubTable->currentRow();
        if (r >= 0) clubTable->removeRow(r);
    });
    auto *findClub = new QPushButton(QObject::tr("Find"), wClub);
    findClub->setToolTip(QObject::tr("Search the club member lists for this callsign"));
    QObject::connect(findClub, &QPushButton::clicked, [clubTable, &p, wClub]() {
        ClubMembers cm(QDir::homePath() + QStringLiteral("/.klogng/data/clubs"));
        const auto found = cm.findForCallsign(p.callsign);
        if (found.isEmpty()) {
            QMessageBox::information(wClub, QObject::tr("KLog - Clubs"),
                QObject::tr("%1 was not found in any club member list.").arg(p.callsign));
            return;
        }
        int added = 0;
        for (const auto &f : found) {
            bool exists = false;
            for (int r = 0; r < clubTable->rowCount(); ++r)
                if (clubTable->item(r, 0) &&
                    clubTable->item(r, 0)->text().trimmed().compare(f.first, Qt::CaseInsensitive) == 0)
                { exists = true; break; }
            if (exists) continue;
            const int r = clubTable->rowCount();
            clubTable->insertRow(r);
            clubTable->setItem(r, 0, new QTableWidgetItem(f.first));
            clubTable->setItem(r, 1, new QTableWidgetItem(f.second));
            added++;
        }
        QMessageBox::information(wClub, QObject::tr("KLog - Clubs"),
            QObject::tr("Found in %1 club(s), %2 added.").arg(found.size()).arg(added));
    });

    auto *clubBtns = new QHBoxLayout;
    clubBtns->addWidget(addClub);
    clubBtns->addWidget(delClub);
    clubBtns->addWidget(findClub);
    auto *logoClub = new QPushButton(QObject::tr("Logo..."), wClub);
    QObject::connect(logoClub, &QPushButton::clicked, [clubTable, wClub]() {
        const int r = clubTable->currentRow();
        if (r < 0 || !clubTable->item(r, 0)) return;
        const QString fn = QFileDialog::getOpenFileName(wClub, QObject::tr("Club logo"), QString(), QObject::tr("Images (*.png *.jpg *.jpeg *.gif)"));
        if (fn.isEmpty()) return;
        QFile f(fn);
        if (f.size() > 65536 || !f.open(QIODevice::ReadOnly)) { QMessageBox::warning(wClub, QObject::tr("KLog - Clubs"), QObject::tr("The logo must be an image of at most 64 KB.")); return; }
        const QByteArray ba = f.readAll(); QPixmap px;
        if (!px.loadFromData(ba)) return;
        clubTable->item(r, 0)->setIcon(QIcon(px.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        clubTable->item(r, 0)->setData(Qt::UserRole, ba);
    });
    clubBtns->addWidget(logoClub);
    clubBtns->addStretch();
    auto *clubLay = new QVBoxLayout(wClub);
    clubLay->addWidget(clubTable, 1);
    clubLay->addLayout(clubBtns);
    if (pm && p.id > 0) {
        const QList<ProfileClub> cl = pm->listClubs(p.id);
        for (const ProfileClub &c : cl) {
            const int r = clubTable->rowCount();
            clubTable->insertRow(r);
            clubTable->setItem(r, 0, new QTableWidgetItem(c.club));
            clubTable->setItem(r, 1, new QTableWidgetItem(c.memberNr));
        }
    }
    tabs.addTab(wClub, QObject::tr("Clubs"));

    // Poga uz pilno KLog konfiguraciju
    auto *fullCfgBtn = new QPushButton(QObject::tr("Full settings..."), &dlg);
    fullCfgBtn->setEnabled(dp != nullptr);
    QObject::connect(fullCfgBtn, &QPushButton::clicked, [&dlg, dp, world, pm, &p]() {
        if (!dp) return;
        SetupDialog sd(dp, world, &dlg);
        sd.init(QString(), 0, true);
        sd.exec();
        // pec aizversanas nolasam UserData atpakal profila
        if (pm && p.id > 0)
            pm->saveSettingsToProfile(p.id, QDir::homePath() + QStringLiteral("/.klogng/klogrc"));
    });

    auto *boxP = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QDialogButtonBox &box = *boxP;
    QObject::connect(&box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(&box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    auto *bottom = new QHBoxLayout;
    bottom->addWidget(fullCfgBtn);
    bottom->addStretch();
    bottom->addWidget(&box);

    QVBoxLayout root(&dlg);
    root.addWidget(&tabs);
    root.addLayout(bottom);

    if (dlg.exec() != QDialog::Accepted) return false;
    if (call.text().trimmed().isEmpty()) return false;

    p.callsign = call.text().trimmed().toUpper();
    p.operatorName = oper.text();
    p.name = name.text();
    p.gridsquare = grid.text().trimmed().toUpper();
    p.qth = qth.text();
    p.cqZone = cqz.value();
    p.ituZone = ituz.value();
    p.comment = comment.text();
    p.address1 = a1.text();  p.address2 = a2.text();
    p.address3 = a3.text();  p.address4 = a4.text();
    p.city = city.text();    p.zipCode = zip.text();
    p.province = prov.text(); p.country = country.text();
    p.rig1 = r1.text();  p.rig2 = r2.text();  p.rig3 = r3.text();
    p.antenna1 = n1.text(); p.antenna2 = n2.text(); p.antenna3 = n3.text();
    p.power = pwr.value();

    if (pm && p.id > 0) {
        QList<ProfileClub> cl;
        for (int r = 0; r < clubTable->rowCount(); ++r) {
            ProfileClub c;
            c.profileId = p.id;
            c.club     = clubTable->item(r,0) ? clubTable->item(r,0)->text() : QString();
            c.memberNr = clubTable->item(r,1) ? clubTable->item(r,1)->text() : QString();
            if (!c.club.trimmed().isEmpty()) cl.append(c);
        }
        pm->setClubs(p.id, cl);
    }
    return true;
}

void StartProfileDialog::newProfile()
{
    Profile p;
    if (!editProfileDialog(this, p, tr("New profile"), world, pm, dataProxy))
        return;
    if (pm->createProfile(p) < 0)
        QMessageBox::warning(this, tr("Error"),
            tr("Could not create the profile. Does callsign %1 already exist?").arg(p.callsign));
    reload();
}

void StartProfileDialog::editSelected()
{
    const int id = currentRowProfileId();
    if (id < 0) return;
    Profile p = pm->getProfile(id);
    if (!editProfileDialog(this, p, tr("Edit profile %1").arg(p.callsign), world, pm, dataProxy))
        return;
    pm->updateProfile(p);
    reload();
}

void StartProfileDialog::deleteSelected()
{
    const int id = currentRowProfileId();
    if (id < 0) return;
    const Profile p = pm->getProfile(id);
    const int n = pm->qsoCount(id);
    bool deleteQsos = false;
    if (n > 0)
    {
        // The profile has QSOs: ask whether they have to be saved first.
        // Two answers only. "Yes" is the default and also the Esc answer: it
        // opens the save dialog, and cancelling that dialog deletes nothing.
        QMessageBox box(QMessageBox::Question, tr("Delete profile?"),
                        tr("Profile %1 contains %2 QSOs.\n\nDo the QSOs have to be saved?")
                            .arg(p.callsign).arg(n),
                        QMessageBox::NoButton, this);
        QPushButton *saveBtn = box.addButton(tr("Yes, save the QSOs to a file first"),
                                             QMessageBox::AcceptRole);
        QPushButton *dropBtn = box.addButton(tr("No, delete the profile and all its QSOs"),
                                             QMessageBox::DestructiveRole);
        box.setDefaultButton(saveBtn);
        box.setEscapeButton(saveBtn);
        box.exec();
        if (box.clickedButton() == saveBtn)
        {
            // Nothing is deleted unless the QSOs were really saved.
            if (!saveProfileQsos(p, n))
                return;
        }
        else if (box.clickedButton() != dropBtn)
            return;
        deleteQsos = true;
    }
    else if (QMessageBox::question(this, tr("Delete profile?"),
                 tr("Delete profile %1 (%2 QSOs)?").arg(p.callsign).arg(n))
             != QMessageBox::Yes)
        return;
    QString err;
    if (pm->deleteProfile(id, &err, deleteQsos))
        forgetProfileFiles(p.callsign, id);
    else
        QMessageBox::warning(this, tr("Cannot delete"), err);
    reload();
}

bool StartProfileDialog::saveProfileQsos(const Profile &p, int n)
{
    if (!world || !dataProxy)
        return false;

    QString safeCall = p.callsign;
    safeCall.replace(QLatin1Char('/'), QLatin1Char('_'));
    const QString suggested = QDir::homePath() + QLatin1Char('/') + safeCall
                              + QLatin1Char('-')
                              + QDate::currentDate().toString(QStringLiteral("yyyyMMdd"))
                              + QStringLiteral(".adi");
    QString fileName = QFileDialog::getSaveFileName(this,
            tr("Save the QSOs of profile %1").arg(p.callsign), suggested,
            tr("ADIF files (*.adi *.adif)"));
    if (fileName.isEmpty())
        return false;                    // cancelled: the profile stays untouched
    if (QFileInfo(fileName).suffix().isEmpty())
        fileName += QStringLiteral(".adi");

    // The same ADIF export that KLog uses everywhere else.
    bool exported = false;
    {
        FileManager fm(dataProxy, world);
        fm.init();
        const QList<int> ids = pm->qsoIds(p.id);
        exported = !ids.isEmpty() && fm.adifQSOsExport(fileName, QString(), ids, ModeADIF);
    }

    // Check the file before anything is deleted: it must hold every QSO.
    int written = 0;
    if (exported)
    {
        QFile f(fileName);
        if (f.open(QIODevice::ReadOnly))
            written = f.readAll().toUpper().count("<EOR>");
    }
    if (!exported || written != n)
    {
        QMessageBox::warning(this, tr("Cannot delete"),
            tr("The QSOs could not be saved to the file, so the profile was not deleted."));
        return false;
    }
    return true;
}

#include <QSqlQuery>
#include <QSqlDatabase>
#include <QVariant>
#include <QDate>

// Uzstada visu profila datu komplektu KLog konfigura (UserData grupa)
static void applyProfileToSettings(QSettings &st, const Profile &ap)
{
    st.beginGroup(QStringLiteral("UserData"));
    if (!ap.callsign.isEmpty())     st.setValue(QStringLiteral("Callsign"), ap.callsign);
    if (!ap.gridsquare.isEmpty())   st.setValue(QStringLiteral("StationLocator"), ap.gridsquare);
    if (!ap.operatorName.isEmpty()) st.setValue(QStringLiteral("Operators"), ap.operatorName);
    if (!ap.name.isEmpty())         st.setValue(QStringLiteral("Name"), ap.name);
    if (ap.cqZone > 0)              st.setValue(QStringLiteral("CQz"), ap.cqZone);
    if (ap.ituZone > 0)             st.setValue(QStringLiteral("ITUz"), ap.ituZone);
    if (!ap.address1.isEmpty())     st.setValue(QStringLiteral("Address1"), ap.address1);
    if (!ap.address2.isEmpty())     st.setValue(QStringLiteral("Address2"), ap.address2);
    if (!ap.address3.isEmpty())     st.setValue(QStringLiteral("Address3"), ap.address3);
    if (!ap.address4.isEmpty())     st.setValue(QStringLiteral("Address4"), ap.address4);
    if (!ap.city.isEmpty())         st.setValue(QStringLiteral("City"), ap.city);
    if (!ap.zipCode.isEmpty())      st.setValue(QStringLiteral("ZipCode"), ap.zipCode);
    if (!ap.province.isEmpty())     st.setValue(QStringLiteral("ProvinceState"), ap.province);
    if (!ap.country.isEmpty())      st.setValue(QStringLiteral("Country"), ap.country);
    if (!ap.rig1.isEmpty())         st.setValue(QStringLiteral("Rig1"), ap.rig1);
    if (!ap.rig2.isEmpty())         st.setValue(QStringLiteral("Rig2"), ap.rig2);
    if (!ap.rig3.isEmpty())         st.setValue(QStringLiteral("Rig3"), ap.rig3);
    if (!ap.antenna1.isEmpty())     st.setValue(QStringLiteral("Antenna1"), ap.antenna1);
    if (!ap.antenna2.isEmpty())     st.setValue(QStringLiteral("Antenna2"), ap.antenna2);
    if (!ap.antenna3.isEmpty())     st.setValue(QStringLiteral("Antenna3"), ap.antenna3);
    if (ap.power > 0)               st.setValue(QStringLiteral("Power"), ap.power);
    st.endGroup();

    st.beginGroup(QStringLiteral("ClubLog"));
    if (!ap.clublogEmail.isEmpty())   st.setValue(QStringLiteral("ClubLogEmail"), ap.clublogEmail);
    if (!ap.clublogPass.isEmpty())    st.setValue(QStringLiteral("ClubLogPass"), ap.clublogPass);
    if (!ap.clublogAppPass.isEmpty()) st.setValue(QStringLiteral("ClubLogAppPass"), ap.clublogAppPass);
    st.endGroup();

    st.beginGroup(QStringLiteral("QRZcom"));
    if (!ap.qrzUser.isEmpty())       st.setValue(QStringLiteral("QRZcomUser"), ap.qrzUser);
    if (!ap.qrzPass.isEmpty())       st.setValue(QStringLiteral("QRZcomPass"), ap.qrzPass);
    if (!ap.qrzLogbookKey.isEmpty()) st.setValue(QStringLiteral("QRZcomLogBookKey"), ap.qrzLogbookKey);
    st.endGroup();

    st.beginGroup(QStringLiteral("eQSL"));
    if (!ap.eqslCall.isEmpty()) st.setValue(QStringLiteral("eQSLCall"), ap.eqslCall);
    if (!ap.eqslPass.isEmpty()) st.setValue(QStringLiteral("eQSLPass"), ap.eqslPass);
    st.endGroup();

    st.beginGroup(QStringLiteral("LoTW"));
    if (!ap.lotwUser.isEmpty()) st.setValue(QStringLiteral("LoTWUser"), ap.lotwUser);
    if (!ap.lotwPass.isEmpty()) st.setValue(QStringLiteral("LoTWPass"), ap.lotwPass);
    st.endGroup();
}

static int lognumberForProfile(ProfileManager *pm, int profileId)
{
    const Profile p = pm->getProfile(profileId);
    if (p.id < 0) return -1;
    QSqlQuery q(QSqlDatabase::database());
    q.prepare(QStringLiteral(
        "SELECT id FROM logs WHERE upper(trim(stationcall)) = :c "
        "ORDER BY id LIMIT 1"));
    q.bindValue(QStringLiteral(":c"), p.callsign);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    // logs ieraksta nav (jauns profils) - izveidojam
    q.prepare(QStringLiteral(
        "INSERT INTO logs (logdate, stationcall, logtype, logtypen) "
        "VALUES (:d, :c, 'DX', 1) RETURNING id"));
    q.bindValue(QStringLiteral(":d"), QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")));
    q.bindValue(QStringLiteral(":c"), p.callsign);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return -1;
}

int StartProfileDialog::chooseProfileOnStartup(ProfileManager *pm, World *world, DataProxy_DuckDB *dp, QWidget *parent)
{
    qApp->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QPalette lp;
    lp.setColor(QPalette::Window,          QColor(0xf0,0xf0,0xf0));
    lp.setColor(QPalette::WindowText,      Qt::black);
    lp.setColor(QPalette::Base,            Qt::white);
    lp.setColor(QPalette::AlternateBase,   QColor(0xe9,0xe9,0xe9));
    lp.setColor(QPalette::Text,            Qt::black);
    lp.setColor(QPalette::Button,          QColor(0xf0,0xf0,0xf0));
    lp.setColor(QPalette::ButtonText,      Qt::black);
    lp.setColor(QPalette::Highlight,       QColor(0x30,0x8c,0xc6));
    lp.setColor(QPalette::HighlightedText, Qt::white);
    lp.setColor(QPalette::ToolTipBase,     Qt::white);
    lp.setColor(QPalette::ToolTipText,     Qt::black);
    lp.setColor(QPalette::PlaceholderText, QColor(0x80,0x80,0x80));
    qApp->setPalette(lp);

    QSettings sett(klogngCfgFile(), QSettings::IniFormat);
    if (sett.value(QLatin1String(SETT_OPEN_LAST), false).toBool()) {
        const int last = sett.value(QLatin1String(SETT_LAST_PROFILE), -1).toInt();
        if (last > 0 && pm->getProfile(last).id == last)
        {
            const int ln = lognumberForProfile(pm, last);
            if (ln > 0)
            {
                const Profile ap = pm->getProfile(last);
                writeActiveProfile(ap.callsign);
                QSettings s2(klogngCfgFile(), QSettings::IniFormat);
                s2.setValue(QStringLiteral("SelectedLog"), ln);
                applyProfileToSettings(s2, ap);
                s2.sync();
            }
            return last;
        }
    }
    StartProfileDialog dlg(pm, world, dp, parent);
    if (dlg.exec() == QDialog::Accepted)
    {
        const int ln = lognumberForProfile(pm, dlg.selectedProfileId());
        if (ln > 0)
        {
            const Profile ap = pm->getProfile(dlg.selectedProfileId());
            writeActiveProfile(ap.callsign);
            QSettings s2(klogngCfgFile(), QSettings::IniFormat);
            s2.setValue(QStringLiteral("SelectedLog"), ln);
            applyProfileToSettings(s2, ap);
            s2.sync();
        }
        return dlg.selectedProfileId();
    }
    return -1;
}

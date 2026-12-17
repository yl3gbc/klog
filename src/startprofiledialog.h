#ifndef KLOGNG_STARTPROFILEDIALOG_H
#define KLOGNG_STARTPROFILEDIALOG_H

#include <QDialog>
#include "profilemanager.h"

class QTableWidget;
class World;
class DataProxy_DuckDB;
class QCheckBox;
class QPushButton;

class StartProfileDialog : public QDialog
{
    Q_OBJECT
public:
    explicit StartProfileDialog(ProfileManager *pm, World *world = nullptr, DataProxy_DuckDB *dp = nullptr, QWidget *parent = nullptr);

    int  selectedProfileId() const { return selectedId; }

    static int chooseProfileOnStartup(ProfileManager *pm, World *world = nullptr, DataProxy_DuckDB *dp = nullptr, QWidget *parent = nullptr);

private slots:
    void openSelected();
    void newProfile();
    void editSelected();
    void deleteSelected();

private:
    void reload();
    int  currentRowProfileId() const;
    // Asks for a file name and saves all QSOs of the profile there (ADIF).
    // Returns true only if the file was written and contains every QSO.
    bool saveProfileQsos(const Profile &p, int n);

    ProfileManager *pm;
    World          *world = nullptr;
    DataProxy_DuckDB *dataProxy = nullptr;
    QTableWidget   *table;
    QCheckBox      *openLastCheck;
    QPushButton    *openBtn;
    QPushButton    *editBtn;
    QPushButton    *deleteBtn;
    int             selectedId = -1;
};

#endif

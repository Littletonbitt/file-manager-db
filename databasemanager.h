#ifndef DATABASEMANAGER_H
#define DATABASEMANAGER_H

#include <QSqlDatabase>
#include <QString>

class DatabaseManager {
public:
    explicit DatabaseManager(const QString &dbPath);
    bool initialize();
    QSqlDatabase database() const { return db; }

    bool hasAnyUsers();
    bool registerUser(const QString &username, const QString &password, QString &errorMsg);
    int authenticateUser(const QString &username, const QString &password);
    QString getUsernameById(int userId);

    bool logOperationTransaction(int userId, const QString &opType, const QString &filename,
                                 const QString &location, qint64 size, const QString &status);
    bool checkFileOwnership(int userId, const QString &location);

private:
    QSqlDatabase db;
};

#endif // DATABASEMANAGER_H


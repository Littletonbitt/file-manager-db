#include "databasemanager.h"
#include "securitymanager.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QRegularExpression>
#include <QDebug>

DatabaseManager::DatabaseManager(const QString &dbPath) {
    db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(dbPath);
}

bool DatabaseManager::initialize() {
    if (!db.open()) return false;

    QSqlQuery query(db);
    query.exec("PRAGMA foreign_keys = ON;");

    bool ok = true;
    ok &= query.exec("CREATE TABLE IF NOT EXISTS Users ("
                     "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                     "username VARCHAR(50) NOT NULL UNIQUE, "
                     "password_hash TEXT NOT NULL);");

    ok &= query.exec("CREATE TABLE IF NOT EXISTS Files ("
                     "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                     "filename VARCHAR(255) NOT NULL, "
                     "created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
                     "size BIGINT, "
                     "location VARCHAR(255) UNIQUE, "
                     "owner_id INT REFERENCES Users(id) ON DELETE SET NULL);");

    ok &= query.exec("CREATE TABLE IF NOT EXISTS Operations ("
                     "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                     "timestamp TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
                     "operation_type VARCHAR(20), "
                     "status VARCHAR(20) DEFAULT 'SUCCESS', "
                     "file_id INT REFERENCES Files(id) ON DELETE CASCADE, "
                     "user_id INT REFERENCES Users(id) ON DELETE SET NULL);");

    query.exec("ALTER TABLE Operations ADD COLUMN status VARCHAR(20) DEFAULT 'SUCCESS';");

    return ok;
}

bool DatabaseManager::hasAnyUsers() {
    QSqlQuery query(db);
    if (query.exec("SELECT COUNT(*) FROM Users;") && query.next()) {
        return query.value(0).toInt() > 0;
    }
    return false;
}

bool DatabaseManager::registerUser(const QString &username, const QString &password, QString &errorMsg) {
    QRegularExpression validUser("^[a-zA-Z0-9_-]{3,32}$");
    if (!validUser.match(username).hasMatch()) {
        errorMsg = "Логин должен содержать 3–32 символа (латиница, цифры, _ или -).";
        return false;
    }
    if (password.length() < 8) {
        errorMsg = "Пароль должен содержать не менее 8 символов.";
        return false;
    }

    QString saltedHash = SecurityManager::hashPassword(password);
    QSqlQuery query(db);
    query.prepare("INSERT INTO Users (username, password_hash) VALUES (:user, :hash);");
    query.bindValue(":user", username);
    query.bindValue(":hash", saltedHash);

    if (!query.exec()) {
        errorMsg = "Пользователь с таким именем уже существует.";
        return false;
    }
    return true;
}

int DatabaseManager::authenticateUser(const QString &username, const QString &password) {
    QSqlQuery query(db);
    query.prepare("SELECT id, password_hash FROM Users WHERE username = :user;");
    query.bindValue(":user", username);

    if (query.exec() && query.next()) {
        int id = query.value(0).toInt();
        QString storedHash = query.value(1).toString();
        if (SecurityManager::verifyPassword(password, storedHash)) {
            return id;
        }
    }
    return -1;
}

QString DatabaseManager::getUsernameById(int userId) {
    QSqlQuery query(db);
    query.prepare("SELECT username FROM Users WHERE id = :id;");
    query.bindValue(":id", userId);
    if (query.exec() && query.next()) {
        return query.value(0).toString();
    }
    return "default";
}

bool DatabaseManager::logOperationTransaction(int userId, const QString &opType, const QString &filename,
                                              const QString &location, qint64 size, const QString &status) {
    if (!db.isOpen()) return false;

    if (!db.transaction()) {
        qDebug() << "Не удалось открыть транзакцию БД:" << db.lastError().text();
        return false;
    }

    int fileId = -1;
    QSqlQuery selectQuery(db);
    selectQuery.prepare("SELECT id FROM Files WHERE location = :location;");
    selectQuery.bindValue(":location", location);

    if (selectQuery.exec() && selectQuery.next()) {
        fileId = selectQuery.value(0).toInt();

        QSqlQuery updateQuery(db);
        updateQuery.prepare("UPDATE Files SET filename = :filename, size = :size, owner_id = :owner_id WHERE id = :id;");
        updateQuery.bindValue(":filename", filename);
        updateQuery.bindValue(":size", size);
        updateQuery.bindValue(":owner_id", userId);
        updateQuery.bindValue(":id", fileId);

        if (!updateQuery.exec()) {
            qDebug() << "Ошибка обновления Files:" << updateQuery.lastError().text();
            db.rollback();
            return false;
        }
    } else {
        QSqlQuery insertQuery(db);
        insertQuery.prepare("INSERT INTO Files (filename, size, location, owner_id) "
                            "VALUES (:filename, :size, :location, :owner_id);");
        insertQuery.bindValue(":filename", filename);
        insertQuery.bindValue(":size", size);
        insertQuery.bindValue(":location", location);
        insertQuery.bindValue(":owner_id", userId);

        if (!insertQuery.exec()) {
            qDebug() << "Ошибка вставки в Files:" << insertQuery.lastError().text();
            db.rollback();
            return false;
        }
        fileId = insertQuery.lastInsertId().toInt();
    }

    QSqlQuery opQuery(db);
    opQuery.prepare("INSERT INTO Operations (operation_type, status, file_id, user_id) "
                    "VALUES (:type, :status, :file_id, :user_id);");
    opQuery.bindValue(":type", opType);
    opQuery.bindValue(":status", status);
    opQuery.bindValue(":file_id", fileId);
    opQuery.bindValue(":user_id", userId);

    if (!opQuery.exec()) {
        qDebug() << "Ошибка записи в Operations:" << opQuery.lastError().text();
        db.rollback();
        return false;
    }

    return db.commit();
}

bool DatabaseManager::checkFileOwnership(int userId, const QString &location) {
    QSqlQuery query(db);
    query.prepare("SELECT owner_id FROM Files WHERE location = :loc;");
    query.bindValue(":loc", location);

    if (query.exec() && query.next()) {
        if (query.value(0).isNull()) return false;
        int ownerId = query.value(0).toInt();
        return ownerId == userId;
    }
    return true;
}



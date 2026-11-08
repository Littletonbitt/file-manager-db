#include "mainwindow.h"

#include <QApplication>
#include <QApplication>
#include <QDialog>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QMessageBox>
#include <QSqlQuery>
#include <QCryptographicHash>
#include <QSqlError>
#include <QDebug>

QString computePasswordHash(const QString &password) {
    QByteArray hashBytes = QCryptographicHash::hash(password.toUtf8(), QCryptographicHash::Sha256);
    return QString(hashBytes.toHex());
}

bool runAuthenticationPrompt(QSqlDatabase &db, int &sessionUserId) {
    QDialog authWindow;
    authWindow.setWindowTitle("System Security Access Panel");
    authWindow.setMinimumSize(320, 160);

    QFormLayout layout(&authWindow);
    QLineEdit *userField = new QLineEdit(&authWindow);
    QLineEdit *passField = new QLineEdit(&authWindow);
    passField->setEchoMode(QLineEdit::Password);

    layout.addRow("Username:", userField);
    layout.addRow("Password:", passField);

    QPushButton *submitButton = new QPushButton("Verify Credentials", &authWindow);
    layout.addWidget(submitButton);

    QObject::connect(submitButton, &QPushButton::clicked, [&]() {
        QString inputUser = userField->text().trimmed();
        QString inputPass = passField->text();

        if (inputUser.isEmpty() || inputPass.isEmpty()) {
            QMessageBox::warning(&authWindow, "Input Validation", "Authentication entries cannot be empty.");
            return;
        }

        QSqlQuery authCheck(db);
        authCheck.prepare("SELECT id, password_hash FROM Users WHERE username = :username;");
        authCheck.bindValue(":username", inputUser);

        if (authCheck.exec() && authCheck.next()) {
            int targetId = authCheck.value(0).toInt();
            QString dbHash = authCheck.value(1).toString();
            QString inputHash = computePasswordHash(inputPass);

            if (dbHash == inputHash) {
                sessionUserId = targetId;
                authWindow.accept();
                return;
            }
        }
        QMessageBox::critical(&authWindow, "Security Rejection", "Access Denied: Invalid credentials provided.");
    });

    return authWindow.exec() == QDialog::Accepted;
}
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE");
    QString db_path = QDir::home().absolutePath();
    QString db_name = db_path + "/file_manager_db.sqlite";
    db.setDatabaseName(db_name);
    if (!db.open()) {
        QMessageBox::critical(nullptr, "Critical System Fault",
                              QString("SQLite engine failed to initialize: %1").arg(db.lastError().text()));
        return -1;
    }

    QSqlQuery pragmaQuery(db);
    pragmaQuery.exec("PRAGMA foreign_keys = ON;");

    QSqlQuery schemaQuery(db);
    schemaQuery.exec("CREATE TABLE IF NOT EXISTS Users ("
                     "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                     "username VARCHAR(50) NOT NULL UNIQUE, "
                     "password_hash TEXT NOT NULL);");


    schemaQuery.exec("CREATE TABLE IF NOT EXISTS Files ("
                     "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                     "filename VARCHAR(255) NOT NULL, "
                     "created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
                     "size BIGINT, "
                     "location VARCHAR(255), "
                     "owner_id INT REFERENCES Users(id) ON DELETE SET NULL);");

    schemaQuery.exec("CREATE TABLE IF NOT EXISTS Operations ("
                     "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                     "timestamp TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
                     "operation_type VARCHAR(20), "
                     "file_id INT REFERENCES Files(id) ON DELETE CASCADE, "
                     "user_id INT REFERENCES Users(id) ON DELETE SET NULL);");

    schemaQuery.exec("SELECT COUNT(*) FROM Users;");
    if (schemaQuery.next() && schemaQuery.value(0).toInt() == 0) {
        schemaQuery.prepare("INSERT INTO Users (username, password_hash) VALUES ('user1', :hash);");
        schemaQuery.bindValue(":hash", computePasswordHash("password"));
        schemaQuery.exec();

        schemaQuery.prepare("INSERT INTO Users (username, password_hash) VALUES ('user2', :hash);");
        schemaQuery.bindValue(":hash", computePasswordHash("password123"));
        schemaQuery.exec();
    }

    int activeSessionUserId = -1;
    if (!runAuthenticationPrompt(db, activeSessionUserId)) {
        return 0;
    }

    MainWindow window(db, activeSessionUserId);
    window.show();
    return app.exec();
}


#include "mainwindow.h"
#include "databasemanager.h"

#include <QApplication>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QMessageBox>
#include <QDir>

bool runAuthenticationPrompt(DatabaseManager &dbManager, int &sessionUserId) {
    QDialog authWindow;
    authWindow.setWindowTitle("System Security Access Panel");
    authWindow.setMinimumSize(360, 190);

    QFormLayout layout(&authWindow);

    if (!dbManager.hasAnyUsers()) {
        QLabel *notice = new QLabel("База пользователей пуста. Создайте первую учетную запись.", &authWindow);
        notice->setWordWrap(true);
        layout.addRow(notice);
    }

    QLineEdit *userField = new QLineEdit(&authWindow);
    QLineEdit *passField = new QLineEdit(&authWindow);
    passField->setEchoMode(QLineEdit::Password);

    layout.addRow("Username:", userField);
    layout.addRow("Password:", passField);

    QHBoxLayout *btnLayout = new QHBoxLayout();
    QPushButton *loginButton = new QPushButton("Verify Credentials", &authWindow);
    QPushButton *registerButton = new QPushButton("Register User", &authWindow);
    btnLayout->addWidget(loginButton);
    btnLayout->addWidget(registerButton);
    layout.addRow(btnLayout);

    QObject::connect(loginButton, &QPushButton::clicked, [&]() {
        QString inputUser = userField->text().trimmed();
        QString inputPass = passField->text();

        if (inputUser.isEmpty() || inputPass.isEmpty()) {
            QMessageBox::warning(&authWindow, "Input Validation", "Поля логина и пароля не могут быть пустыми.");
            return;
        }

        int userId = dbManager.authenticateUser(inputUser, inputPass);
        if (userId > 0) {
            sessionUserId = userId;
            authWindow.accept();
        } else {
            QMessageBox::critical(&authWindow, "Security Rejection", "Access Denied: Неверные учетные данные.");
        }
    });

    QObject::connect(registerButton, &QPushButton::clicked, [&]() {
        QString inputUser = userField->text().trimmed();
        QString inputPass = passField->text();
        QString errorMsg;

        if (dbManager.registerUser(inputUser, inputPass, errorMsg)) {
            QMessageBox::information(&authWindow, "Registration Success",
                                     "Пользователь успешно зарегистрирован. Теперь выполните вход.");
            passField->clear();
        } else {
            QMessageBox::warning(&authWindow, "Registration Error", errorMsg);
        }
    });

    return authWindow.exec() == QDialog::Accepted;
}

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    QString dbPath = QDir::home().absolutePath() + "/file_manager_db.sqlite";
    DatabaseManager dbManager(dbPath);

    if (!dbManager.initialize()) {
        QMessageBox::critical(nullptr, "Critical System Fault", "Не удалось инициализировать базу данных SQLite.");
        return -1;
    }

    int activeSessionUserId = -1;
    if (!runAuthenticationPrompt(dbManager, activeSessionUserId)) {
        return 0;
    }

    MainWindow window(&dbManager, activeSessionUserId);
    window.show();
    return app.exec();
}

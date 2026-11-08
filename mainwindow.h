#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QListWidgetItem>
#include <QFileInfo>
#include <QDir>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QSqlDatabase database, int authenticatedUserId, QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void on_showDrivesButton_clicked();
    void onFileItemDoubleClicked(QListWidgetItem* item);
    void on_radioButton_toggled(bool checked);
    void on_backButton_clicked();
    void showContextMenu(const QPoint& pos);
    void on_searchPath_returnPressed();
    bool openf(const QFileInfo& fileInfo, const QString& realName);
    void setMemoryInfo();
    void on_viewTrashButton_clicked();
    void onFileItemClicked(QListWidgetItem* item);

private:
    Ui::MainWindow *ui;
    QDir current_dir;
    bool all_files;
    QSqlDatabase db;
    int current_user_id;
    QString user_home_jail;

    void updateDisplay();
    void compressToZip(const QFileInfo& file);
    void extractZip(const QFileInfo& file);
    void removeFileOrDirInfo(const QFileInfo& file);
    void exportSessionToJson();
    void exportAuditLogToXml();
    void logOperation(const QString &operation_type, const QString &filename, const QString &location, qint64 size);
};
#endif // MAINWINDOW_H

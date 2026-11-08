#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include <QMenu>
#include <QAction>
#include <QTextStream>
#include <QFileDialog>
#include <QFile>
#include <QUrl>
#include <QDesktopServices>
#include <QProcess>
#include <QStorageInfo>
#include <QDebug>
#include <QVBoxLayout>
#include <QFileSystemWatcher>
#include <QMessageBox>
#include <QInputDialog>
#include <QXmlStreamWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

MainWindow::MainWindow(QSqlDatabase database, int authenticatedUserId, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , db(database)
    , current_user_id(authenticatedUserId)
{
    ui->setupUi(this);
    ui->listWidget->setViewMode(QListWidget::IconMode);
    ui->listWidget->setResizeMode(QListWidget::Adjust);
    ui->listWidget->setMovement(QListWidget::Static);
    ui->listWidget->setSpacing(15);

    QString current_username = "default";
    QSqlQuery query(db);
    query.prepare("SELECT username FROM Users WHERE id = :id;");
    query.bindValue(":id", current_user_id);
    if (query.exec() && query.next()) {
        current_username = query.value(0).toString();
    }

    user_home_jail = QString("/home/%1").arg(current_username);
    current_dir = QDir(user_home_jail);

    if (!current_dir.exists()) {
        current_dir = QDir::home();
        user_home_jail = current_dir.absolutePath();
    }

    ui->searchPath->setText(current_dir.absolutePath());
    all_files = false;
    ui->listWidget->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(ui->listWidget, &QListWidget::itemDoubleClicked, this, &MainWindow::onFileItemDoubleClicked);
    connect(ui->listWidget, &QListWidget::customContextMenuRequested, this, &MainWindow::showContextMenu);
    connect(ui->listWidget, &QListWidget::itemClicked, this, &MainWindow::onFileItemClicked);

    updateDisplay();
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::onFileItemClicked(QListWidgetItem* item)
{
    if (!item) return;
    QString realName = item->data(Qt::UserRole).toString();
    QString fullPath = current_dir.absoluteFilePath(realName);
    QFileInfo fileInfo(fullPath);

    if (fileInfo.isDir()) {
        ui->fileInfo->setText(QString("Selected Folder: %1").arg(realName));
    } else {
        double fileSize = static_cast<double>(fileInfo.size());
        QString sizeText;

        if (fileSize >= 1024 * 1024 * 1024) {
            sizeText = QString("%1 GB").arg(fileSize / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
        } else if (fileSize >= 1024 * 1024) {
            sizeText = QString("%1 MB").arg(fileSize / (1024.0 * 1024.0), 0, 'f', 1);
        } else if (fileSize >= 1024) {
            sizeText = QString("%1 KB").arg(fileSize / 1024.0, 0, 'f', 0);
        } else {
            sizeText = QString("%1 Bytes").arg(fileSize);
        }
        ui->fileInfo->setText(QString("Selected: %1 (%2)").arg(realName).arg(sizeText));
    }
}

void refreshPopupDrives(QListWidget* drivesList){
    drivesList->clear();
    QList<QStorageInfo> volumes = QStorageInfo::mountedVolumes();
    for (const QStorageInfo& storage: volumes){
        if (!storage.isValid() || !storage.isReady()){
            continue;
        }
        QString storage_name = storage.name();
        QString storage_path = storage.rootPath();
        if (storage_name.isEmpty()){
            if (storage_path == "/"){
                storage_name = "System Root";
            } else {
                storage_name = QDir(storage_path).dirName();
            }
        }

        storage_name = QString("%1 (%2)").arg(storage_name).arg(storage_path);
        double total_gb = static_cast<double>(storage.bytesTotal()) / (1024*1024*1024 );
        double available_gb = static_cast<double>(storage.bytesAvailable()) / (1024*1024*1024);

        QString drive_text = QString("%1\nFree: %2 GB Total %3 GB")
                                 .arg(storage_name)
                                 .arg(available_gb, 0, 'f', 1)
                                 .arg(total_gb, 0, 'f', 1);
        QListWidgetItem* item = new QListWidgetItem(drive_text, drivesList);
        item->setIcon(drivesList->style()->standardIcon(QStyle::SP_DriveHDIcon));
        item->setData(Qt::UserRole, storage_path);
    }
}

void MainWindow::exportSessionToJson()
{
    QString targetFilePath = current_dir.absoluteFilePath("session_snapshot.json");
    QFile file(targetFilePath);

    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::critical(this, "JSON Error", "Could not create JSON export file. Check system path permissions.");
        return;
    }

    QJsonObject rootObj;
    rootObj["timestamp"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    rootObj["active_operator_id"] = current_user_id;
    rootObj["monitored_sandbox_jail"] = user_home_jail;
    rootObj["current_working_directory"] = current_dir.absolutePath();

    QJsonArray itemsArray;
    QFileInfoList entries = current_dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);

    for (const QFileInfo& entry : entries) {
        QJsonObject itemObj;
        itemObj["name"] = entry.fileName();
        itemObj["type"] = entry.isDir() ? "directory" : "file";
        itemObj["size_bytes"] = entry.size();
        itemObj["last_modified"] = entry.lastModified().toString(Qt::ISODate);
        itemsArray.append(itemObj);
    }
    rootObj["directory_contents"] = itemsArray;

    QJsonDocument doc(rootObj);
    file.write(doc.toJson(QJsonDocument::Indented));
    file.close();

    QFileInfo generatedFile(targetFilePath);
    logOperation("create", "session_snapshot.json", targetFilePath, generatedFile.size());

    QMessageBox::information(this, "Success", QString("JSON Session Snapshot successfully generated:\n%1").arg(targetFilePath));
    updateDisplay();
}

void MainWindow::exportAuditLogToXml()
{
    QString targetFilePath = current_dir.absoluteFilePath("audit_history_report.xml");
    QFile file(targetFilePath);

    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::critical(this, "XML Error", "Could not create XML export report file.");
        return;
    }

    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);

    xml.writeStartDocument();
    xml.writeStartElement("audit_report");
    xml.writeAttribute("generated_at", QDateTime::currentDateTime().toString(Qt::ISODate));
    xml.writeAttribute("owner_id", QString::number(current_user_id));

    QSqlQuery query(db);
    query.prepare("SELECT o.timestamp, o.operation_type, f.filename, f.location, f.size "
                  "FROM Operations o "
                  "JOIN Files f ON o.file_id = f.id "
                  "WHERE o.user_id = :user_id "
                  "ORDER BY o.timestamp DESC;");
    query.bindValue(":user_id", current_user_id);

    xml.writeStartElement("transactions_ledger");

    if (query.exec()) {
        while (query.next()) {
            xml.writeStartElement("operation");
            xml.writeTextElement("timestamp", query.value(0).toString());
            xml.writeTextElement("type", query.value(1).toString());
            xml.writeTextElement("target_name", query.value(2).toString());
            xml.writeTextElement("absolute_path", query.value(3).toString());
            xml.writeTextElement("file_size_bytes", query.value(4).toString());

            xml.writeEndElement();
        }
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();

    file.close();

    QFileInfo generatedFile(targetFilePath);
    logOperation("create", "audit_history_report.xml", targetFilePath, generatedFile.size());

    QMessageBox::information(this, "Success", QString("XML Relational Report successfully compiled:\n%1").arg(targetFilePath));
    updateDisplay();
}


void MainWindow::on_showDrivesButton_clicked(){
    QDialog* popup = new QDialog(this);
    popup->setWindowTitle("Storage Devices");
    popup->setMinimumSize(320,400);
    popup->resize(350,450);
    popup->setWindowModality(Qt::WindowModal);
    QVBoxLayout* layout = new QVBoxLayout(popup);
    layout->setContentsMargins(10,10,10,10);
    QListWidget* drivesList = new QListWidget(popup);
    drivesList->setSpacing(8);
    drivesList->setIconSize(QSize(32,32));
    layout->addWidget(drivesList);

    refreshPopupDrives(drivesList);
    QFileSystemWatcher* watcher = new QFileSystemWatcher(popup);

#if defined(Q_OS_LINUX)
    watcher->addPath("/media");
    watcher->addPath("/run/media");
#elif defined(Q_OS_MACOS)
    watcher->addPath("/Volumes");
#endif
    connect(watcher, &QFileSystemWatcher::directoryChanged, popup, [drivesList](){
        refreshPopupDrives(drivesList);
    });
    connect(drivesList, &QListWidget::itemClicked, this, [this,popup](QListWidgetItem* item){
        QString selected_path = item->data(Qt::UserRole).toString();

        QString cleanTargetPath = QDir::cleanPath(selected_path);
        if (!cleanTargetPath.startsWith(this->user_home_jail)) {
            QMessageBox::critical(popup, "Access Denied", "Security Violation: Target volume path is outside of your jail constraints.");
            return;
        }

        this->current_dir = QDir(selected_path);
        this->updateDisplay();
        popup->close();
    });
    popup->exec();
    popup->deleteLater();
}

void MainWindow::updateDisplay()
{
    ui->listWidget->clear();
    const int MAX_LEN = 8;
    QDir::Filters filters = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden;
    QFileInfoList allEntries = current_dir.entryInfoList(filters, QDir::DirsFirst | QDir::Name);
    QFileInfoList entriesToDisplay;
    int totalCount = allEntries.count();
    int hidden = 0;
    for (const QFileInfo& entry: allEntries){
        if (entry.isHidden()){
            ++hidden;
            if (all_files){
                entriesToDisplay.append(entry);
            }
        } else {
            entriesToDisplay.append(entry);
        }
    }
    int listCount = entriesToDisplay.count();
    QString statusText;
    if (all_files){
        statusText = QString("%1 items").arg(totalCount);
    } else {
        if (hidden > 0){
            statusText = QString("%1 items (%2 hidden)").arg(listCount).arg(hidden);
        } else {
            statusText = QString("%1 items").arg(listCount);
        }
    }
    for (const QFileInfo& entry: entriesToDisplay){
        QString originalName = entry.fileName();
        QString displayName = originalName;
        if (displayName.length() > MAX_LEN){
            displayName = displayName.left(MAX_LEN) + "...";
        }
        QListWidgetItem* item = new QListWidgetItem(displayName, ui->listWidget);
        item->setData(Qt::UserRole, originalName);
        if (entry.isDir()){
            item->setIcon(style()->standardIcon(QStyle::SP_DirIcon));
        } else {
            item->setIcon(style()->standardIcon(QStyle::SP_FileIcon));
        }
    }
    ui->listCount->setText(statusText);
    ui->searchPath->setText(current_dir.absolutePath());
    ui->fileInfo->clear();
    setMemoryInfo();
}

void MainWindow::setMemoryInfo()
{
    QStorageInfo storage(current_dir.absolutePath());
    storage.refresh();

    if (storage.isValid() && storage.isReady()){
        double memory_total = storage.bytesTotal() / 1024.0 / 1024.0 / 1024.0;
        double memory_available = storage.bytesAvailable() / 1024.0 / 1024.0 / 1024.0;
        ui->fileInfo->setText(QString("Free space: %1 GB (Total %2 GB)")
                                  .arg(memory_available)
                                  .arg(memory_total)
                              );
    } else {
        ui->fileInfo->setText("Storage metrics unavailable");
    }
}

void MainWindow::on_radioButton_toggled(bool checked)
{
    all_files = checked;
    updateDisplay();
}

void MainWindow::onFileItemDoubleClicked(QListWidgetItem* item)
{
    if (!ui->listWidget->currentItem()) return;
    QString target = item->data(Qt::UserRole).toString();

    QString targetFullPath = QDir::cleanPath(current_dir.absoluteFilePath(target));
    if (!targetFullPath.startsWith(user_home_jail)) {
        QMessageBox::warning(this, "Access Denied", "Jail Guardrail: Cannot navigate outside your profile boundary scope.");
        return;
    }

    if (current_dir.cd(target)){
        updateDisplay();
    }

    if (!(ui->listWidget->count())){
        new QListWidgetItem("Nothing to show", ui->listWidget);
    }
}

void MainWindow::on_backButton_clicked()
{
    if (current_dir.absolutePath() == user_home_jail) {
        QMessageBox::warning(this, "Access Denied", "Jail Guardrail: Cannot ascend out of your assigned user home scope directory.");
        return;
    }
    current_dir.cdUp();
    updateDisplay();
}

void MainWindow::on_searchPath_returnPressed()
{
    QString userInput = ui->searchPath->text();
    QDir newDir(userInput);
    QString cleanNewPath = QDir::cleanPath(newDir.absolutePath());

    if (newDir.exists(userInput)){
        if (!cleanNewPath.startsWith(user_home_jail)) {
            QMessageBox::critical(this, "Access Denied", "Violation Exception: Absolute target path is out of user space.");
            ui->searchPath->setText(current_dir.absolutePath());
            return;
        }
        current_dir = newDir;
        updateDisplay();
    } else {
        ui->searchPath->setText(current_dir.absolutePath());
    }
}

bool MainWindow::openf(const QFileInfo& fileInfo, const QString& realName){
    QString suffix = fileInfo.suffix().toLower();
    QString workDir = current_dir.absolutePath();

    QStringList code_ext = {"c", "py", "", "rs", "ts", "js", "cpp"};
    if (code_ext.contains(suffix)){
        QString appVi = "/usr/bin/vi";
        QString lxterminal = "/usr/bin/lxterminal";
        if (QFile::exists(lxterminal)){
            QStringList arguments;
            arguments << "-e" << appVi << realName;
            return QProcess::startDetached(lxterminal, arguments, workDir);
        }
    }
    QStringList docs_ext = {"doc", "docx", "docs"};
    if (docs_ext.contains(suffix)){
        return QDesktopServices::openUrl(QUrl::fromLocalFile(fileInfo.absoluteFilePath()));
    }

    if (suffix == "pdf" || suffix == "bin") {
        return QDesktopServices::openUrl(QUrl::fromLocalFile(fileInfo.absoluteFilePath()));
    }

    return QDesktopServices::openUrl(QUrl::fromLocalFile(fileInfo.absoluteFilePath()));
}

void MainWindow::compressToZip(const QFileInfo& file){
    QProcess* process = new QProcess(this);
    QString workDir = current_dir.absolutePath();
    QString zipName = file.baseName() + ".zip";
    QString absoluteZipPath = current_dir.absoluteFilePath(zipName);

    connect(process, &QProcess::finished, this, [this, process, zipName, absoluteZipPath](){
        QFileInfo zipInfo(absoluteZipPath);
        logOperation("create", zipName, absoluteZipPath, zipInfo.size());
        updateDisplay();
        process->deleteLater();
    });

    QString programZip = "zip";
    QStringList arguments;
    if (file.isDir()){
        arguments << "-r" << zipName << file.fileName();
    } else {
        arguments << zipName << file.fileName();
    }

    process->setWorkingDirectory(workDir);
    process->start(programZip, arguments);
}

void MainWindow::extractZip(const QFileInfo& file){
    QProcess* process = new QProcess(this);
    QString workDir = current_dir.absolutePath();
    connect(process, &QProcess::finished, this, [this,process](){
        updateDisplay();
        process->deleteLater();
    });
    QString program = "unzip";
    QStringList arguments;
    arguments << "-o" << file.fileName();

    process->setWorkingDirectory(workDir);
    process->start(program, arguments);
}

void MainWindow::removeFileOrDirInfo(const QFileInfo& file){
    QMessageBox::StandardButton reply;
    reply = QMessageBox::question(this, "Confirm Deletion",
                                  QString("Are you sure you want to permanently delete this file"),
                                  QMessageBox::Yes | QMessageBox::No
                                  );
    if (reply == QMessageBox::No){
        return;
    }
    QString targetName = file.fileName();
    QString targetPath = file.absoluteFilePath();
    qint64 targetSize = file.size();
    bool success = false;
    if (file.isDir()){
        QDir dirToDelete(file.absoluteFilePath());
        success = dirToDelete.removeRecursively();
    } else {
        success = QFile::remove(file.absoluteFilePath());
    }

    if (success){
        logOperation("delete", targetName, targetPath, targetSize);
        updateDisplay();
    } else {
        QMessageBox::critical(this, "Error", "Could not delete file. Check your file permissions");
    }
}

void MainWindow::on_viewTrashButton_clicked(){
    QString linuxTrashPath = QDir::homePath() + "/.local/share/Trash/files";
    QDesktopServices::openUrl(QUrl::fromLocalFile(linuxTrashPath));
}

void MainWindow::showContextMenu(const QPoint& pos)
{
    QListWidgetItem* item = ui->listWidget->itemAt(pos);
    QMenu menu(this);

    if (item) {
        QString realName = item->data(Qt::UserRole).toString();
        QAction* openAction = menu.addAction("Open");
        QAction* deleteAction = menu.addAction("Delete");
        QAction* compressZipAction = nullptr;
        QAction* extractZipAction = nullptr;

        QString fullPath = current_dir.absoluteFilePath(realName);
        QFileInfo fileInfo(fullPath);

        if (fileInfo.suffix().toLower() == "zip") {
            extractZipAction = menu.addAction("Extract here");
        } else {
            compressZipAction = menu.addAction("Compress to zip");
        }

        QAction* selectedAction = menu.exec(ui->listWidget->mapToGlobal(pos));

        if (selectedAction == openAction) {
            if (fileInfo.isDir()) {
                QString cleanTargetPath = QDir::cleanPath(fullPath);
                if (!cleanTargetPath.startsWith(user_home_jail)) {
                    QMessageBox::critical(this, "Access Denied", "Violation Hook: Out of boundary bounds execution blocked.");
                    return;
                }
                if (current_dir.cd(realName)) {
                    current_dir = fullPath;
                    updateDisplay();
                }
            } else {
                bool success = openf(fileInfo, realName);
                if (!success) {
                    qDebug() << "Failed to open the file. No default app found or access denied.";
                }
            }
        } else if (selectedAction == compressZipAction) {
            compressToZip(fileInfo);
        } else if (selectedAction == extractZipAction) {
            extractZip(fileInfo);
        } else if (selectedAction == deleteAction) {
            removeFileOrDirInfo(fileInfo);
        }

    } else {
        QAction* createDirAction = menu.addAction("New Folder");
        QAction* createFileAction = menu.addAction("New File");
        menu.addSeparator();
        QAction* exportJsonAction = menu.addAction("Export Session Snapshot (JSON)");
        QAction* exportXmlAction = menu.addAction("Export Audit Log History (XML)");

        QAction* selectedAction = menu.exec(ui->listWidget->mapToGlobal(pos));

        if (selectedAction == createDirAction) {
            bool ok;
            QString dirName = QInputDialog::getText(this, "New Folder",
                                                    "Enter folder name:", QLineEdit::Normal,
                                                    "New Folder", &ok);
            if (ok && !dirName.isEmpty()) {
                if (current_dir.mkdir(dirName)) {
                    logOperation("create", dirName, current_dir.absoluteFilePath(dirName), 0);
                    updateDisplay();
                } else {
                    QMessageBox::critical(this, "Error", "Could not create folder. It might already exist.");
                }
            }
        }

        else if (selectedAction == createFileAction) {
            bool ok;
            QString fileName = QInputDialog::getText(this, "New File",
                                                     "Enter file name:", QLineEdit::Normal,
                                                     "untitled.txt", &ok);
            if (ok && !fileName.isEmpty()) {
                QString fullFilePath = current_dir.absoluteFilePath(fileName);
                QFile file(fullFilePath);
                if (file.open(QIODevice::WriteOnly)) {
                    file.close();
                    logOperation("create", fileName, fullFilePath, 0);
                    updateDisplay();
                } else {
                    QMessageBox::critical(this, "Error", "Could not create file. Check permissions.");
                }
            }
        } else if (selectedAction == exportJsonAction) {
            exportSessionToJson();
        } else if (selectedAction == exportXmlAction) {
            exportAuditLogToXml();
        }
    }
}

void MainWindow::logOperation(const QString &operation_type, const QString &filename, const QString &location, qint64 size)
{
    if (!db.isOpen()) return;

    QSqlQuery query;
    query.prepare("INSERT INTO Files (filename, size, location, owner_id) "
                  "VALUES (:filename, :size, :location, :owner_id) RETURNING id;");
    query.bindValue(":filename", filename);
    query.bindValue(":size", size);
    query.bindValue(":location", location);
    query.bindValue(":owner_id", current_user_id);

    if (!query.exec() || !query.next()) {
        qDebug() << "Failed to log file metadata relations entry:" << query.lastError().text();
        return;
    }
    int file_id = query.value(0).toInt();

    query.prepare("INSERT INTO Operations (operation_type, file_id, user_id) "
                  "VALUES (:type, :file_id, :user_id);");
    query.bindValue(":type", operation_type);
    query.bindValue(":file_id", file_id);
    query.bindValue(":user_id", current_user_id);

    if (!query.exec()) {
        qDebug() << "Failed to commit operational ledger transaction history:" << query.lastError().text();
    }
}


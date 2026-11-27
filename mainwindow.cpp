#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "securitymanager.h"

#include <QMenu>
#include <QAction>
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
#include <QPlainTextEdit>
#include <QPushButton>
#include <QXmlStreamWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSqlQuery>
#include <QDateTime>

MainWindow::MainWindow(DatabaseManager *databaseManager, int authenticatedUserId, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , dbManager(databaseManager)
    , current_user_id(authenticatedUserId)
{
    ui->setupUi(this);
    ui->listWidget->setViewMode(QListWidget::IconMode);
    ui->listWidget->setResizeMode(QListWidget::Adjust);
    ui->listWidget->setMovement(QListWidget::Static);
    ui->listWidget->setSpacing(15);

    QString current_username = dbManager->getUsernameById(current_user_id);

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

void MainWindow::openTextEditorDialog(const QFileInfo &fileInfo)
{
    const qint64 MAX_TEXT_SIZE = 2 * 1024 * 1024;
    if (fileInfo.size() > MAX_TEXT_SIZE) {
        QMessageBox::warning(this, "Size Limit", "Файл превышает лимит 2 МБ для встроенного текстового редактора.");
        return;
    }

    QFile file(fileInfo.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        dbManager->logOperationTransaction(current_user_id, "read", fileInfo.fileName(),
                                           fileInfo.absoluteFilePath(), fileInfo.size(), "FAILED");
        QMessageBox::critical(this, "Read Error", "Не удалось открыть файл для чтения.");
        return;
    }

    QByteArray content = file.readAll();
    file.close();

    QDialog editorDialog(this);
    editorDialog.setWindowTitle("Text Editor: " + fileInfo.fileName());
    editorDialog.resize(650, 480);

    QVBoxLayout *layout = new QVBoxLayout(&editorDialog);
    QPlainTextEdit *textEdit = new QPlainTextEdit(&editorDialog);
    textEdit->setPlainText(QString::fromUtf8(content));

    QPushButton *saveBtn = new QPushButton("Save File", &editorDialog);
    layout->addWidget(textEdit);
    layout->addWidget(saveBtn);

    connect(saveBtn, &QPushButton::clicked, [&]() {
        if (!dbManager->checkFileOwnership(current_user_id, fileInfo.absoluteFilePath())) {
            dbManager->logOperationTransaction(current_user_id, "modify", fileInfo.fileName(),
                                               fileInfo.absoluteFilePath(), fileInfo.size(), "DENIED");
            QMessageBox::critical(&editorDialog, "Access Denied", "Вы не являетесь владельцем этого файла.");
            return;
        }

        QByteArray newData = textEdit->toPlainText().toUtf8();
        if (newData.size() > MAX_TEXT_SIZE) {
            QMessageBox::warning(&editorDialog, "Size Limit", "Размер текста превышает допустимый лимит 2 МБ.");
            return;
        }

        QFile outFile(fileInfo.absoluteFilePath());
        if (outFile.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            outFile.write(newData);
            outFile.close();
            dbManager->logOperationTransaction(current_user_id, "modify", fileInfo.fileName(),
                                               fileInfo.absoluteFilePath(), newData.size(), "SUCCESS");
            updateDisplay();
            editorDialog.accept();
        } else {
            dbManager->logOperationTransaction(current_user_id, "modify", fileInfo.fileName(),
                                               fileInfo.absoluteFilePath(), fileInfo.size(), "FAILED");
            QMessageBox::critical(&editorDialog, "Write Error", "Ошибка сохранения файла.");
        }
    });

    editorDialog.exec();
}

void MainWindow::importAndValidateJson(const QFileInfo &fileInfo)
{
    QJsonObject parsedObj;
    QString errorMsg;
    if (SecurityManager::parseAndValidateJson(fileInfo.absoluteFilePath(), parsedObj, errorMsg)) {
        dbManager->logOperationTransaction(current_user_id, "validate_json", fileInfo.fileName(),
                                           fileInfo.absoluteFilePath(), fileInfo.size(), "SUCCESS");
        int count = parsedObj["directory_contents"].toArray().size();
        QString ts = parsedObj["timestamp"].toString();
        QMessageBox::information(this, "JSON Validated",
                                 QString("JSON прошел проверку схемы.\nДата снимка: %1\nЭлементов: %2")
                                     .arg(ts).arg(count));
    } else {
        dbManager->logOperationTransaction(current_user_id, "validate_json", fileInfo.fileName(),
                                           fileInfo.absoluteFilePath(), fileInfo.size(), "FAILED");
        QMessageBox::critical(this, "JSON Validation Error", errorMsg);
    }
}

void MainWindow::importAndValidateXml(const QFileInfo &fileInfo)
{
    QString summary;
    QString errorMsg;
    if (SecurityManager::parseAndValidateAuditXml(fileInfo.absoluteFilePath(), summary, errorMsg)) {
        dbManager->logOperationTransaction(current_user_id, "validate_xml", fileInfo.fileName(),
                                           fileInfo.absoluteFilePath(), fileInfo.size(), "SUCCESS");
        QMessageBox::information(this, "XML Validated", summary);
    } else {
        dbManager->logOperationTransaction(current_user_id, "validate_xml", fileInfo.fileName(),
                                           fileInfo.absoluteFilePath(), fileInfo.size(), "FAILED");
        QMessageBox::critical(this, "XML Validation Error", errorMsg);
    }
}

void MainWindow::exportSessionToJson()
{
    QString targetFilePath = current_dir.absoluteFilePath("session_snapshot.json");
    QFile file(targetFilePath);

    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbManager->logOperationTransaction(current_user_id, "export_json", "session_snapshot.json",
                                           targetFilePath, 0, "FAILED");
        QMessageBox::critical(this, "JSON Error", "Could not create JSON export file.");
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
    dbManager->logOperationTransaction(current_user_id, "export_json", "session_snapshot.json",
                                       targetFilePath, generatedFile.size(), "SUCCESS");

    QMessageBox::information(this, "Success", QString("JSON Session Snapshot generated:\n%1").arg(targetFilePath));
    updateDisplay();
}

void MainWindow::exportAuditLogToXml()
{
    QString targetFilePath = current_dir.absoluteFilePath("audit_history_report.xml");
    QFile file(targetFilePath);

    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbManager->logOperationTransaction(current_user_id, "export_xml", "audit_history_report.xml",
                                           targetFilePath, 0, "FAILED");
        QMessageBox::critical(this, "XML Error", "Could not create XML export report file.");
        return;
    }

    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);

    xml.writeStartDocument();
    xml.writeStartElement("audit_report");
    xml.writeAttribute("generated_at", QDateTime::currentDateTime().toString(Qt::ISODate));
    xml.writeAttribute("owner_id", QString::number(current_user_id));

    QSqlQuery query(dbManager->database());
    query.prepare("SELECT o.timestamp, o.operation_type, o.status, f.filename, f.location, f.size "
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
            xml.writeTextElement("status", query.value(2).toString());
            xml.writeTextElement("target_name", query.value(3).toString());
            xml.writeTextElement("absolute_path", query.value(4).toString());
            xml.writeTextElement("file_size_bytes", query.value(5).toString());
            xml.writeEndElement();
        }
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();

    file.close();

    QFileInfo generatedFile(targetFilePath);
    dbManager->logOperationTransaction(current_user_id, "export_xml", "audit_history_report.xml",
                                       targetFilePath, generatedFile.size(), "SUCCESS");

    QMessageBox::information(this, "Success", QString("XML Relational Report compiled:\n%1").arg(targetFilePath));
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

        if (!SecurityManager::isPathWithinJail(selected_path, this->user_home_jail)) {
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
                                  .arg(memory_available, 0, 'f', 1)
                                  .arg(memory_total, 0, 'f', 1));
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
    if (!item) return;
    QString target = item->data(Qt::UserRole).toString();
    QString targetFullPath = current_dir.absoluteFilePath(target);

    if (!SecurityManager::isPathWithinJail(targetFullPath, user_home_jail)) {
        QMessageBox::warning(this, "Access Denied", "Jail Guardrail: Cannot navigate outside your profile boundary scope.");
        return;
    }

    QFileInfo info(targetFullPath);
    if (info.isDir()) {
        if (current_dir.cd(target)){
            updateDisplay();
        }
        if (!(ui->listWidget->count())){
            new QListWidgetItem("Nothing to show", ui->listWidget);
        }
    } else {
        openf(info, target);
    }
}

void MainWindow::on_backButton_clicked()
{
    if (QDir::cleanPath(current_dir.absolutePath()) == QDir::cleanPath(user_home_jail)) {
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

    if (newDir.exists()){
        if (!SecurityManager::isPathWithinJail(newDir.absolutePath(), user_home_jail)) {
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
    Q_UNUSED(realName);
    QString suffix = fileInfo.suffix().toLower();

    QStringList text_ext = {"txt", "md", "c", "py", "rs", "ts", "js", "cpp", "h", "hpp", "json", "xml", "log", "csv", "html"};
    if (text_ext.contains(suffix) || suffix.isEmpty()){
        openTextEditorDialog(fileInfo);
        return true;
    }

    return QDesktopServices::openUrl(QUrl::fromLocalFile(fileInfo.absoluteFilePath()));
}

void MainWindow::compressToZip(const QFileInfo& file){
    const qint64 MAX_COMPRESS_INPUT = 200 * 1024 * 1024;
    if (!file.isDir() && file.size() > MAX_COMPRESS_INPUT) {
        QMessageBox::warning(this, "Size Limit", "Файл превышает максимальный размер для архивации (200 МБ).");
        return;
    }

    QProcess* process = new QProcess(this);
    QString workDir = current_dir.absolutePath();
    QString zipName = file.baseName() + ".zip";
    QString absoluteZipPath = current_dir.absoluteFilePath(zipName);

    connect(process, &QProcess::finished, this, [this, process, zipName, absoluteZipPath](int exitCode){
        QFileInfo zipInfo(absoluteZipPath);
        QString status = (exitCode == 0) ? "SUCCESS" : "FAILED";
        dbManager->logOperationTransaction(current_user_id, "compress", zipName,
                                           absoluteZipPath, zipInfo.size(), status);
        updateDisplay();
        process->deleteLater();
    });

    QStringList arguments;
    if (file.isDir()){
        arguments << "-r" << zipName << file.fileName();
    } else {
        arguments << zipName << file.fileName();
    }

    process->setWorkingDirectory(workDir);
    process->start("zip", arguments);
}

void MainWindow::extractZip(const QFileInfo& file){
    QString errorMsg;
    if (!SecurityManager::validateZipArchive(file.absoluteFilePath(), errorMsg)) {
        dbManager->logOperationTransaction(current_user_id, "extract", file.fileName(),
                                           file.absoluteFilePath(), file.size(), "BLOCKED_SECURITY");
        QMessageBox::critical(this, "ZIP Security Alert", errorMsg);
        return;
    }

    QProcess* process = new QProcess(this);
    QString workDir = current_dir.absolutePath();
    connect(process, &QProcess::finished, this, [this, process, file](int exitCode){
        QString status = (exitCode == 0) ? "SUCCESS" : "FAILED";
        dbManager->logOperationTransaction(current_user_id, "extract", file.fileName(),
                                           file.absoluteFilePath(), file.size(), status);
        updateDisplay();
        process->deleteLater();
    });

    QStringList arguments;
    arguments << "-o" << file.fileName();

    process->setWorkingDirectory(workDir);
    process->start("unzip", arguments);
}

void MainWindow::removeFileOrDirInfo(const QFileInfo& file){
    if (!dbManager->checkFileOwnership(current_user_id, file.absoluteFilePath())) {
        dbManager->logOperationTransaction(current_user_id, "delete", file.fileName(),
                                           file.absoluteFilePath(), file.size(), "DENIED");
        QMessageBox::critical(this, "Access Denied", "Вы не являетесь владельцем данного объекта в БД.");
        return;
    }

    QMessageBox::StandardButton reply;
    reply = QMessageBox::question(this, "Confirm Deletion",
                                  QString("Are you sure you want to permanently delete '%1'?").arg(file.fileName()),
                                  QMessageBox::Yes | QMessageBox::No);
    if (reply == QMessageBox::No){
        return;
    }

    QString targetName = file.fileName();
    QString targetPath = file.absoluteFilePath();
    qint64 targetSize = file.size();
    bool success = false;

    if (file.isDir()){
        QDir dirToDelete(targetPath);
        success = dirToDelete.removeRecursively();
    } else {
        success = QFile::remove(targetPath);
    }

    if (success){
        dbManager->logOperationTransaction(current_user_id, "delete", targetName, targetPath, targetSize, "SUCCESS");
        updateDisplay();
    } else {
        dbManager->logOperationTransaction(current_user_id, "delete", targetName, targetPath, targetSize, "FAILED");
        QMessageBox::critical(this, "Error", "Could not delete file. Check your file permissions.");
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
        QAction* openAction = menu.addAction("Open / Edit");
        QAction* deleteAction = menu.addAction("Delete");
        QAction* compressZipAction = nullptr;
        QAction* extractZipAction = nullptr;
        QAction* validateJsonAction = nullptr;
        QAction* validateXmlAction = nullptr;

        QString fullPath = current_dir.absoluteFilePath(realName);
        QFileInfo fileInfo(fullPath);
        QString suffix = fileInfo.suffix().toLower();

        if (suffix == "zip") {
            extractZipAction = menu.addAction("Extract here (Verified)");
        } else {
            compressZipAction = menu.addAction("Compress to zip");
        }

        if (suffix == "json") {
            validateJsonAction = menu.addAction("Parse & Validate JSON Schema");
        } else if (suffix == "xml") {
            validateXmlAction = menu.addAction("Parse & Validate XML (Anti-XXE)");
        }

        QAction* selectedAction = menu.exec(ui->listWidget->mapToGlobal(pos));
        if (!selectedAction) return;

        if (selectedAction == openAction) {
            if (fileInfo.isDir()) {
                if (!SecurityManager::isPathWithinJail(fullPath, user_home_jail)) {
                    QMessageBox::critical(this, "Access Denied", "Violation Hook: Out of boundary bounds execution blocked.");
                    return;
                }
                if (current_dir.cd(realName)) {
                    updateDisplay();
                }
            } else {
                openf(fileInfo, realName);
            }
        } else if (selectedAction == compressZipAction) {
            compressToZip(fileInfo);
        } else if (selectedAction == extractZipAction) {
            extractZip(fileInfo);
        } else if (selectedAction == validateJsonAction) {
            importAndValidateJson(fileInfo);
        } else if (selectedAction == validateXmlAction) {
            importAndValidateXml(fileInfo);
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
        if (!selectedAction) return;

        if (selectedAction == createDirAction) {
            bool ok;
            QString dirName = QInputDialog::getText(this, "New Folder",
                                                    "Enter folder name:", QLineEdit::Normal,
                                                    "New Folder", &ok);
            if (ok && !dirName.isEmpty()) {
                QString fullDirPath = current_dir.absoluteFilePath(dirName);
                if (!SecurityManager::isPathWithinJail(fullDirPath, user_home_jail)) {
                    QMessageBox::critical(this, "Access Denied", "Недопустимое имя или путь директории.");
                    return;
                }
                if (current_dir.mkdir(dirName)) {
                    dbManager->logOperationTransaction(current_user_id, "create_dir", dirName, fullDirPath, 0, "SUCCESS");
                    updateDisplay();
                } else {
                    dbManager->logOperationTransaction(current_user_id, "create_dir", dirName, fullDirPath, 0, "FAILED");
                    QMessageBox::critical(this, "Error", "Could not create folder. It might already exist.");
                }
            }
        } else if (selectedAction == createFileAction) {
            bool ok;
            QString fileName = QInputDialog::getText(this, "New File",
                                                     "Enter file name:", QLineEdit::Normal,
                                                     "untitled.txt", &ok);
            if (ok && !fileName.isEmpty()) {
                QString fullFilePath = current_dir.absoluteFilePath(fileName);
                if (!SecurityManager::isPathWithinJail(fullFilePath, user_home_jail)) {
                    QMessageBox::critical(this, "Access Denied", "Недопустимое имя или путь файла.");
                    return;
                }
                QFile file(fullFilePath);
                if (file.open(QIODevice::WriteOnly)) {
                    file.close();
                    dbManager->logOperationTransaction(current_user_id, "create_file", fileName, fullFilePath, 0, "SUCCESS");
                    updateDisplay();
                } else {
                    dbManager->logOperationTransaction(current_user_id, "create_file", fileName, fullFilePath, 0, "FAILED");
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

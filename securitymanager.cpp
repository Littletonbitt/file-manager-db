#include "securitymanager.h"
#include <QCryptographicHash>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QDir>
#include <QProcess>
#include <QRegularExpression>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QXmlStreamReader>

QString SecurityManager::hashPassword(const QString &password) {
    QByteArray salt(16, Qt::Uninitialized);
    QRandomGenerator::global()->fillRange(
        reinterpret_cast<quint32*>(salt.data()),
        salt.size() / sizeof(quint32)
        );

    const int iterations = 100000;
    QByteArray key = QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, password.toUtf8(), salt, iterations, 32
        );

    return QString("%1:%2:%3")
        .arg(iterations)
        .arg(QString(salt.toHex()))
        .arg(QString(key.toHex()));
}

bool SecurityManager::verifyPassword(const QString &password, const QString &storedHash) {
    QStringList parts = storedHash.split(':');
    if (parts.size() != 3) return false;

    bool ok = false;
    int iterations = parts.at(0).toInt(&ok);
    if (!ok || iterations <= 0) return false;

    QByteArray salt = QByteArray::fromHex(parts.at(1).toUtf8());
    QByteArray expectedKey = QByteArray::fromHex(parts.at(2).toUtf8());

    QByteArray derivedKey = QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, password.toUtf8(), salt, iterations, expectedKey.size()
        );

    if (derivedKey.size() != expectedKey.size()) return false;
    volatile char diff = 0;
    for (int i = 0; i < derivedKey.size(); ++i) {
        diff |= derivedKey.at(i) ^ expectedKey.at(i);
    }
    return diff == 0;
}

bool SecurityManager::isPathWithinJail(const QString &targetPath, const QString &jailPath) {
    QString cleanTarget = QDir::cleanPath(QFileInfo(targetPath).absoluteFilePath());
    QString cleanJail = QDir::cleanPath(QFileInfo(jailPath).absoluteFilePath());

    if (cleanTarget == cleanJail) return true;
    if (!cleanJail.endsWith('/')) cleanJail += '/';

    return cleanTarget.startsWith(cleanJail);
}


bool SecurityManager::validateZipArchive(const QString &zipPath, QString &errorMsg,
                                         qint64 maxUncompressedBytes,
                                         double maxCompressionRatio,
                                         int maxFileCount,
                                         int maxDepth) {
    QFileInfo zipInfo(zipPath);
    if (!zipInfo.exists() || !zipInfo.isFile()) {
        errorMsg = "Файл архива не найден.";
        return false;
    }

    QProcess proc;
    proc.start("unzip", QStringList() << "-l" << zipPath);
    if (!proc.waitForFinished(5000)) {
        errorMsg = "Таймаут проверки архива.";
        return false;
    }

    if (proc.exitCode() != 0) {
        errorMsg = "Архив поврежден или не является корректным ZIP-файлом.";
        return false;
    }

    QString output = QString::fromUtf8(proc.readAllStandardOutput());
    QStringList lines = output.split('\n');

    qint64 totalUncompressed = 0;
    int fileCount = 0;
    QRegularExpression rx("^\\s*(\\d+)\\s+\\d{4}-\\d{2}-\\d{2}\\s+\\d{2}:\\d{2}\\s+(.+)$");

    for (const QString &line : lines) {
        QRegularExpressionMatch match = rx.match(line);
        if (match.hasMatch()) {
            qint64 size = match.captured(1).toLongLong();
            QString entryName = match.captured(2).trimmed();

            if (entryName.contains("..") || entryName.startsWith('/')) {
                errorMsg = QString("Обнаружена попытка Zip-Slip в пути: %1").arg(entryName);
                return false;
            }
            if (entryName.endsWith(".zip", Qt::CaseInsensitive)) {
                errorMsg = "Вложенные ZIP-архивы запрещены политикой безопасности.";
                return false;
            }
            int depth = entryName.count('/');
            if (depth > maxDepth) {
                errorMsg = QString("Превышена максимальная глубина вложенности (%1).").arg(maxDepth);
                return false;
            }

            totalUncompressed += size;
            fileCount++;

            if (fileCount > maxFileCount) {
                errorMsg = QString("Превышен лимит файлов в архиве (%1).").arg(maxFileCount);
                return false;
            }
            if (totalUncompressed > maxUncompressedBytes) {
                errorMsg = QString("Превышен лимит распаковки (%1 МБ).").arg(maxUncompressedBytes / (1024 * 1024));
                return false;
            }
        }
    }

    qint64 compressedSize = zipInfo.size();
    if (compressedSize > 0) {
        double ratio = static_cast<double>(totalUncompressed) / compressedSize;
        if (ratio > maxCompressionRatio) {
            errorMsg = QString("Подозрительный коэффициент сжатия (%1x). Возможна Zip-бомба.").arg(ratio, 0, 'f', 1);
            return false;
        }
    }

    return true;
}

bool SecurityManager::parseAndValidateJson(const QString &filePath, QJsonObject &outObj, QString &errorMsg) {
    QFile file(filePath);
    if (file.size() > 5 * 1024 * 1024) {
        errorMsg = "Размер JSON-файла превышает лимит 5 МБ.";
        return false;
    }
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        errorMsg = "Не удалось открыть JSON-файл для чтения.";
        return false;
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        errorMsg = QString("Ошибка синтаксиса JSON: %1").arg(parseError.errorString());
        return false;
    }

    QJsonObject obj = doc.object();
    if (!obj.contains("timestamp") || !obj["timestamp"].isString() ||
        !obj.contains("active_operator_id") || !obj["active_operator_id"].isDouble() ||
        !obj.contains("monitored_sandbox_jail") || !obj["monitored_sandbox_jail"].isString() ||
        !obj.contains("directory_contents") || !obj["directory_contents"].isArray()) {
        errorMsg = "Ошибка валидации схемы JSON: отсутствуют обязательные поля или неверный тип данных.";
        return false;
    }

    QJsonArray contents = obj["directory_contents"].toArray();
    for (const QJsonValue &val : contents) {
        if (!val.isObject()) {
            errorMsg = "Ошибка валидации схемы JSON: элемент directory_contents не является объектом.";
            return false;
        }
        QJsonObject item = val.toObject();
        if (!item.contains("name") || !item["name"].isString() ||
            !item.contains("type") || !item["type"].isString() ||
            !item.contains("size_bytes") || !item["size_bytes"].isDouble()) {
            errorMsg = "Ошибка валидации схемы JSON: некорректная структура элемента файла.";
            return false;
        }
    }

    outObj = obj;
    return true;
}

bool SecurityManager::parseAndValidateAuditXml(const QString &filePath, QString &summaryOut, QString &errorMsg) {
    QFile file(filePath);
    if (file.size() > 5 * 1024 * 1024) {
        errorMsg = "Размер XML-файла превышает лимит 5 МБ.";
        return false;
    }
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        errorMsg = "Не удалось открыть XML-файл для чтения.";
        return false;
    }

    QXmlStreamReader xml(&file);
    xml.setEntityExpansionLimit(0);

    int opCount = 0;
    bool hasRoot = false;
    bool hasLedger = false;

    while (!xml.atEnd() && !xml.hasError()) {
        QXmlStreamReader::TokenType token = xml.readNext();

        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
            errorMsg = "Security Violation: Обнаружены DTD или внешние сущности (XXE заблокирован).";
            return false;
        }

        if (token == QXmlStreamReader::StartElement) {
            if (xml.name() == QLatin1String("audit_report")) {
                hasRoot = true;
                if (!xml.attributes().hasAttribute("owner_id") || !xml.attributes().hasAttribute("generated_at")) {
                    errorMsg = "Ошибка схемы XML: отсутствуют обязательные атрибуты audit_report.";
                    return false;
                }
            } else if (xml.name() == QLatin1String("transactions_ledger")) {
                hasLedger = true;
            } else if (xml.name() == QLatin1String("operation")) {
                if (!hasLedger) {
                    errorMsg = "Ошибка схемы XML: элемент operation вне transactions_ledger.";
                    return false;
                }
                opCount++;
            }
        }
    }

    if (xml.hasError()) {
        errorMsg = QString("Ошибка парсинга XML: %1").arg(xml.errorString());
        return false;
    }
    if (!hasRoot || !hasLedger) {
        errorMsg = "Ошибка схемы XML: некорректная структура корневых элементов.";
        return false;
    }

    summaryOut = QString("XML-отчет прошел проверку схемы и Anti-XXE.\nЗаписей операций в отчете: %1").arg(opCount);
    return true;
}

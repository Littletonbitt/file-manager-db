#ifndef SECURITYMANAGER_H
#define SECURITYMANAGER_H

#include <QString>
#include <QFileInfo>
#include <QJsonObject>

class SecurityManager {
public:
    static QString hashPassword(const QString &password);
    static bool verifyPassword(const QString &password, const QString &storedHash);

    static bool isPathWithinJail(const QString &targetPath, const QString &jailPath);

    static bool validateZipArchive(const QString &zipPath, QString &errorMsg,
                                   qint64 maxUncompressedBytes = 100 * 1024 * 1024,
                                   double maxCompressionRatio = 50.0,
                                   int maxFileCount = 1000,
                                   int maxDepth = 10);

    static bool parseAndValidateJson(const QString &filePath, QJsonObject &outObj, QString &errorMsg);
    static bool parseAndValidateAuditXml(const QString &filePath, QString &summaryOut, QString &errorMsg);
};

#endif // SECURITYMANAGER_H
